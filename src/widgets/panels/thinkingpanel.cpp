/// @file thinkingpanel.cpp
/// @brief 思考ドックの中身の実装

#include "thinkingpanel.h"
#include "actionbinding.h"
#include "fontsizecontrol.h"

#include "analysissettings.h"
#include "engineinfowidget.h"
#include "shogienginethinkingmodel.h"
#include "thinkingtableview.h"
#include "enginestatusmodel.h"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <utility>

ThinkingPanel::ThinkingPanel(const ArrowActions& actions, QWidget* parent)
    : QWidget(parent)
    , m_fontSize(AnalysisSettings::thinkingFontSize)
    , m_arrowActions(actions)
{
    Q_ASSERT(m_arrowActions.match && m_arrowActions.ponder);
    // 表やスクロールバーの描き直しをドック・メインウィンドウへ広げない
    setAutoFillBackground(true);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);

    auto* controls = new QHBoxLayout;
    const auto* fontButtons = FontSizeControl::createToolButtons(
        this, &m_fontSize, QStringLiteral("thinkingFontDecrease"), QStringLiteral("thinkingFontIncrease"));
    for (auto* button : {fontButtons->decreaseButton(), fontButtons->increaseButton()}) controls->addWidget(button);
    m_matchArrows = new QCheckBox(tr("対局中の矢印表示"), this);
    m_matchArrows->setObjectName(QStringLiteral("matchArrows"));
    m_ponderArrows = new QCheckBox(tr("先読み側も表示"), this);
    m_ponderArrows->setObjectName(QStringLiteral("ponderArrows"));
    m_ponderArrows->setToolTip(tr("Ponder中の応手を青の破線で表示します。エンジンの先読み設定は変更しません。"));
    controls->addWidget(m_matchArrows);
    controls->addWidget(m_ponderArrows);
    controls->addStretch();
    v->addLayout(controls);
    m_arrowDescription = new QLabel(this);
    m_arrowDescription->setObjectName(QStringLiteral("matchArrowDescription"));
    m_arrowDescription->setWordWrap(true);
    v->addWidget(m_arrowDescription);
    ActionBinding::bindCheckable(m_matchArrows, m_arrowActions.match);
    ActionBinding::bindCheckable(m_ponderArrows, m_arrowActions.ponder);
    connect(m_arrowActions.match, &QAction::toggled, this, &ThinkingPanel::updateArrowControls);
    connect(m_arrowActions.ponder, &QAction::toggled, this, &ThinkingPanel::updateArrowControls);
    updateArrowControls();

    m_info1 = new EngineInfoWidget(this);
    m_info1->setObjectName(QStringLiteral("engineInfo1"));
    m_view1 = new ThinkingTableView(AnalysisSettings::ThinkingTable::Match, this);
    m_view1->setObjectName(QStringLiteral("thinkingView1"));
    m_info2 = new EngineInfoWidget(this);
    m_info2->setObjectName(QStringLiteral("engineInfo2"));
    m_view2 = new ThinkingTableView(AnalysisSettings::ThinkingTable::Match, this);

    // 情報帯は思考の表と続けて置く（帯の下の線は表の上の線が兼ねる）
    for (const auto& [info, view] : {std::pair<EngineInfoWidget*, ThinkingTableView*>{m_info1, m_view1},
                                     {m_info2, m_view2}}) {
        auto* block = new QVBoxLayout;
        block->setSpacing(0);
        block->addWidget(info);
        block->addWidget(view, 1);
        v->addLayout(block, 1);
    }

    // 2つの表は1つの列幅を使う（片方で変えて保存した幅を、もう片方が読み直す）
    connect(m_view1, &ThinkingTableView::userColumnWidthChanged, m_view2, &ThinkingTableView::reloadColumnWidths);
    connect(m_view2, &ThinkingTableView::userColumnWidthChanged, m_view1, &ThinkingTableView::reloadColumnWidths);
    connect(m_view1, &ThinkingTableView::pvRowClicked, this, &ThinkingPanel::pvRowClicked);
    connect(m_view2, &ThinkingTableView::pvRowClicked, this, &ThinkingPanel::pvRowClicked);
    connect(m_view1, &ThinkingTableView::thinkingRowContextMenuAboutToShow, this, &ThinkingPanel::rowContextMenuAboutToShow);
    connect(m_view2, &ThinkingTableView::thinkingRowContextMenuAboutToShow, this, &ThinkingPanel::rowContextMenuAboutToShow);
    connect(&m_fontSize, &FontSizeHelper::fontSizeChanged, this, &ThinkingPanel::applyFontSize);
    // 保存した大きさ（未保存なら 10pt）をいつも付ける。アプリの既定の書体が 10pt でない環境
    // （Windows 9pt・macOS 13pt）でも、起動直後から A-/A+ と同じ大きさにする
    applyFontSize();

    // 2つ目のエンジンは使うときだけ出す
    setSecondEngineVisible(false);
}

void ThinkingPanel::setModels(ShogiEngineThinkingModel* thinking1, ShogiEngineThinkingModel* thinking2,
                              EngineStatusModel* log1, EngineStatusModel* log2)
{
    m_view1->setThinkingModel(thinking1);
    m_view2->setThinkingModel(thinking2);
    m_info1->setModel(log1);
    m_info2->setModel(log2);
}

void ThinkingPanel::setSecondEngineVisible(bool on)
{
    m_info2->setVisible(on);
    m_view2->setVisible(on);
}

void ThinkingPanel::setArrowDisplayState(bool considerationActive, const QString& ponderDescription)
{
    m_arrowConsideration = considerationActive;
    m_ponderDescription = ponderDescription;
    updateArrowControls();
}

void ThinkingPanel::clearSelection(const ShogiEngineThinkingModel* model)
{
    for (ThinkingTableView* view : {m_view1, m_view2}) {
        if (view->thinkingModel() == model) view->clearRowSelection();
    }
}

void ThinkingPanel::applyFontSize()
{
    const int size = m_fontSize.fontSize();
    m_info1->setFontSize(size);
    m_info2->setFontSize(size);
    m_view1->setFontPointSize(size);
    m_view2->setFontPointSize(size);
}

void ThinkingPanel::updateArrowControls()
{
    const bool consideration = m_arrowConsideration;
    const bool match = m_arrowActions.match->isChecked();
    m_matchArrows->setEnabled(!consideration);
    m_ponderArrows->setEnabled(!consideration && match);
    QString description;
    if (consideration) {
        description = tr("検討中の矢印表示は検討タブで設定します。");
    } else if (match) {
        description = tr("赤の実線：手番側");
        if (m_arrowActions.ponder->isChecked()) description += tr(" ／ 青の破線：先読み側");
        if (!m_ponderDescription.isEmpty())
            description += QStringLiteral(" — ") + m_ponderDescription;
    }
    m_arrowDescription->setText(description);
    m_arrowDescription->setVisible(!description.isEmpty());
}
