/// @file tsumeprogressfilterbar.cpp
/// @brief 詰将棋問題一覧の、挑戦状況での絞り込みの実装

#include "tsumeprogressfilterbar.h"

#include "apptheme.h"
#include "flowlayout.h"

#include <QButtonGroup>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>

TsumeProgressFilterBar::TsumeProgressFilterBar(QWidget* parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
{
    setObjectName(QStringLiteral("tsumeProgressFilter"));
    setAccessibleName(tr("挑戦状況"));
    auto* layout = new FlowLayout(this, 0, 6, 6);
    static constexpr std::array<const char*, 4> kNames{"tsumeFilterAll", "tsumeFilterUntried", "tsumeFilterUnsolved",
                                                       "tsumeFilterSolved"};
    const std::array<QString, 4> toolTips{tr("すべての問題を表示します"), tr("まだ挑戦していない問題だけを表示します"),
                                          tr("挑戦したが、まだ正解していない問題だけを表示します"),
                                          tr("正解した問題だけを表示します")};
    for (int i = 0; i < 4; ++i) {
        const auto at = static_cast<std::size_t>(i);
        auto* button = new QPushButton(this);
        button->setObjectName(QLatin1String(kNames.at(at)));
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setToolTip(toolTips.at(at));
        AppTheme::setRole(button, AppTheme::Role::SegmentButton);
        m_group->addButton(button, i);
        layout->addWidget(button);
    }
    m_group->button(0)->setChecked(true);
    setCounts({});
    connect(m_group, &QButtonGroup::idToggled, this, &TsumeProgressFilterBar::onIdToggled);
}

int TsumeProgressFilterBar::count() const
{
    return static_cast<int>(m_group->buttons().size());
}

int TsumeProgressFilterBar::currentIndex() const
{
    return m_group->checkedId();
}

void TsumeProgressFilterBar::setCurrentIndex(int index)
{
    if (QAbstractButton* button = m_group->button(index)) button->setChecked(true);
}

void TsumeProgressFilterBar::setCurrentIndexSilently(int index)
{
    const QSignalBlocker blocker(this);
    setCurrentIndex(index);
}

void TsumeProgressFilterBar::setCounts(const std::array<int, 4>& counts)
{
    const std::array<QString, 4> labels{tr("すべて"), tr("まだ"), tr("未正解"), tr("正解")};
    for (int i = 0; i < 4; ++i) {
        const auto at = static_cast<std::size_t>(i);
        m_group->button(i)->setText(labels.at(at) + QLatin1Char(' ') + QLocale().toString(counts.at(at)));
    }
}

void TsumeProgressFilterBar::onIdToggled(int id, bool checked)
{
    if (checked) emit currentIndexChanged(id);
}
