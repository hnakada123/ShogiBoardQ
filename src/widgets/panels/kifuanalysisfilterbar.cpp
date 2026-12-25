/// @file kifuanalysisfilterbar.cpp
/// @brief 棋譜解析の結果の表の絞り込みの帯の実装

#include "kifuanalysisfilterbar.h"

#include "apptheme.h"
#include "kifuanalysislistmodel.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QToolButton>

namespace {
/// 絞り込みのボタンの組（AppTheme トークンで統一し、押しているボタンを濃く塗る）
QString segmentStyle(bool first, bool last)
{
    using namespace AppTheme::Colors;
    const QString radius = first && last ? QStringLiteral("5px")
        : first ? QStringLiteral("0px; border-top-left-radius: 5px; border-bottom-left-radius: 5px")
        : last ? QStringLiteral("0px; border-top-right-radius: 5px; border-bottom-right-radius: 5px")
               : QStringLiteral("0px");
    return QStringLiteral(
               "QToolButton { background: %1; color: %2; border: 1px solid %3; padding: 2px 10px;"
               "  border-radius: %4; %5 }"
               "QToolButton:hover { background: %6; }"
               "QToolButton:checked { background: %7; color: %8; border-color: %9; }")
        .arg(QLatin1String(kSecondaryBg), QLatin1String(kSecondaryText), QLatin1String(kSecondaryBorder),
             radius, first ? QString() : QStringLiteral("margin-left: -1px;"),
             QLatin1String(kSecondaryHoverBg), QLatin1String(kToolCheckedText),
             QLatin1String(kPrimaryText), QLatin1String(kToolCheckedText));
}

/// id のボタンだけを押した状態にする（-1 ならどれも押さない）
void checkOnly(QButtonGroup* group, int id)
{
    const QSignalBlocker blocker(group);
    group->setExclusive(false);
    const QList<QAbstractButton*> buttons = group->buttons();
    for (QAbstractButton* button : buttons) button->setChecked(group->id(button) == id);
    group->setExclusive(true);
}
} // namespace

KifuAnalysisFilterBar::KifuAnalysisFilterBar(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("analysisFilterBar"));
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_movesGroup = addGroup(layout, tr("表示する手"),
                            {{QStringLiteral("analysisFilterAll"), tr("すべての手")},
                             {QStringLiteral("analysisFilterJudged"), tr("判定のついた手")},
                             {QStringLiteral("analysisFilterNotBest"), tr("最善手と違う手")}});
    static_assert(static_cast<int>(KifuAnalysisFilter::Moves::All) == 0
                  && static_cast<int>(KifuAnalysisFilter::Moves::Judged) == 1
                  && static_cast<int>(KifuAnalysisFilter::Moves::NotBest) == 2);
    m_movesGroup->button(0)->setToolTip(tr("解析したすべての手を表示します"));
    m_movesGroup->button(1)->setToolTip(tr("緩手・疑問手・悪手の手だけを表示します"));
    m_movesGroup->button(2)->setToolTip(tr("エンジンの最善手と違う手だけを表示します"));
    connect(m_movesGroup, &QButtonGroup::idClicked, this, &KifuAnalysisFilterBar::onMovesChosen);

    m_sideGroup = addGroup(layout, tr("手番"),
                           {{QStringLiteral("analysisSideBoth"), tr("両方")},
                            {QStringLiteral("analysisSideBlack"), tr("▲先手")},
                            {QStringLiteral("analysisSideWhite"), tr("△後手")}});
    static_assert(static_cast<int>(KifuAnalysisFilter::Side::Both) == 0
                  && static_cast<int>(KifuAnalysisFilter::Side::Black) == 1
                  && static_cast<int>(KifuAnalysisFilter::Side::White) == 2);
    connect(m_sideGroup, &QButtonGroup::idClicked, this, &KifuAnalysisFilterBar::onSideChosen);

    layout->addWidget(createPill());
    layout->addStretch(1);
    setFilter(KifuAnalysisFilter{}, 0);
}

QButtonGroup* KifuAnalysisFilterBar::addGroup(QHBoxLayout* layout, const QString& caption,
                                              const QList<std::pair<QString, QString>>& buttons)
{
    auto* group = new QButtonGroup(this);
    auto* label = new QLabel(caption, this);
    AppTheme::setRole(label, AppTheme::Role::MutedText);
    layout->addWidget(label);
    layout->addSpacing(6);
    for (int i = 0; i < buttons.size(); ++i) {
        auto* button = new QToolButton(this);
        button->setObjectName(buttons.at(i).first);
        button->setText(buttons.at(i).second);
        button->setCheckable(true);
        button->setStyleSheet(segmentStyle(i == 0, i == buttons.size() - 1));
        group->addButton(button, i);
        layout->addWidget(button);
    }
    layout->addSpacing(18);
    return group;
}

QWidget* KifuAnalysisFilterBar::createPill()
{
    using namespace AppTheme::Colors;
    m_pillBox = new QWidget(this);
    m_pillBox->setObjectName(QStringLiteral("analysisFilterPillBox"));
    m_pillBox->setStyleSheet(QStringLiteral(
        "QWidget#analysisFilterPillBox { background: %1; border: 1px solid %2; border-radius: 12px; }")
                                 .arg(QLatin1String(kErrorBannerBg), QLatin1String(kErrorBannerBorder)));
    m_pillBox->setAttribute(Qt::WA_StyledBackground);
    m_pill = new QLabel(m_pillBox);
    m_pill->setObjectName(QStringLiteral("analysisFilterPill"));
    m_pill->setStyleSheet(QStringLiteral("QLabel { color: %1; background: transparent; }")
                              .arg(QLatin1String(kErrorBannerText)));
    auto* clear = new QToolButton(m_pillBox);
    clear->setObjectName(QStringLiteral("analysisFilterClear"));
    clear->setText(QStringLiteral("×"));
    clear->setAutoRaise(true);
    clear->setToolTip(tr("絞り込みを解除して、すべての手を表示します"));
    clear->setAccessibleName(tr("絞り込みを解除"));
    clear->setStyleSheet(QStringLiteral(
        "QToolButton { color: %1; border: none; padding: 0px 6px; background: transparent; }"
        "QToolButton:hover { background: %2; border-radius: 9px; }")
                             .arg(QLatin1String(kErrorBannerText), QLatin1String(kErrorBannerBorder)));
    connect(clear, &QToolButton::clicked, this, &KifuAnalysisFilterBar::onClearClicked);

    auto* layout = new QHBoxLayout(m_pillBox);
    layout->setContentsMargins(10, 1, 2, 1);
    layout->setSpacing(2);
    layout->addWidget(m_pill);
    layout->addWidget(clear);
    return m_pillBox;
}

void KifuAnalysisFilterBar::setFilter(const KifuAnalysisFilter& filter, int shownCount)
{
    using Moves = KifuAnalysisFilter::Moves;
    using Side = KifuAnalysisFilter::Side;
    m_filter = filter;
    // 判定の数から選んだときは「表示する手」のどれも押さない
    checkOnly(m_movesGroup, filter.moves == Moves::Quality ? -1 : static_cast<int>(filter.moves));
    checkOnly(m_sideGroup, static_cast<int>(filter.side));

    if (filter.isAll()) {
        m_pillBox->setVisible(false);
        return;
    }
    QString text;
    if (filter.moves == Moves::Quality) {
        const QString quality = KifuAnalysisListModel::qualityName(filter.quality);
        text = filter.side == Side::Both
            ? tr("%1だけを表示（%2手）").arg(quality).arg(shownCount)
            : tr("%1の%2だけを表示（%3手）")
                  .arg(filter.side == Side::Black ? tr("先手") : tr("後手"), quality).arg(shownCount);
    } else {
        text = tr("%1手を表示").arg(shownCount);
    }
    m_pill->setText(text);
    m_pillBox->setVisible(true);
}

void KifuAnalysisFilterBar::onMovesChosen(int id)
{
    KifuAnalysisFilter next = m_filter;
    next.moves = static_cast<KifuAnalysisFilter::Moves>(id);
    next.quality = KifuAnalysisRow::MoveQuality::None;
    emit filterRequested(next);
}

void KifuAnalysisFilterBar::onSideChosen(int id)
{
    KifuAnalysisFilter next = m_filter;
    next.side = static_cast<KifuAnalysisFilter::Side>(id);
    emit filterRequested(next);
}

void KifuAnalysisFilterBar::onClearClicked()
{
    emit filterRequested(KifuAnalysisFilter{});
}
