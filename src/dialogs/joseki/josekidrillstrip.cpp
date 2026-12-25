/// @file josekidrillstrip.cpp
/// @brief 定跡学習のドリルで、自分の手ごとの正誤と残りを並べて示す帯の実装

#include "josekidrillstrip.h"

#include "apptheme.h"

#include <QPainter>

namespace {

constexpr int kSpacing = 4;

} // namespace

JosekiDrillStrip::JosekiDrillStrip(QWidget* parent)
    : QWidget(parent)
{
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
}

void JosekiDrillStrip::setSteps(const QList<JosekiStudySession::DrillStep>& steps)
{
    if (steps == m_steps) return;
    const bool resized = steps.size() != m_steps.size();
    m_steps = steps;

    using Step = JosekiStudySession::DrillStep;
    const QString summary = tr("一度で正解: %1 手、間違えたかヒントを使った手: %2 手、残り: %3 手")
                                .arg(m_steps.count(Step::Clean))
                                .arg(m_steps.count(Step::Missed))
                                .arg(m_steps.count(Step::Current) + m_steps.count(Step::Upcoming));
    setToolTip(summary);
    setAccessibleName(summary);
    if (resized) updateGeometry();
    update();
}

int JosekiDrillStrip::chipSide() const { return fontMetrics().height() + 8; }

int JosekiDrillStrip::chipsPerRow(int width) const
{
    return qMax(1, (width + kSpacing) / (chipSide() + kSpacing));
}

int JosekiDrillStrip::heightForWidth(int width) const
{
    const int perRow = chipsPerRow(width);
    const int rows = qMax(1, (static_cast<int>(m_steps.size()) + perRow - 1) / perRow);
    return rows * (chipSide() + kSpacing) - kSpacing;
}

QSize JosekiDrillStrip::sizeHint() const
{
    const int width = 8 * (chipSide() + kSpacing) - kSpacing;
    return {width, heightForWidth(width)};
}

QSize JosekiDrillStrip::minimumSizeHint() const { return {chipSide(), chipSide()}; }

void JosekiDrillStrip::paintEvent(QPaintEvent*)
{
    using Step = JosekiStudySession::DrillStep;
    namespace Colors = AppTheme::Colors;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int side = chipSide();
    const int perRow = chipsPerRow(width());
    for (qsizetype i = 0; i < m_steps.size(); ++i) {
        const int column = static_cast<int>(i) % perRow;
        const int x = isRightToLeft() ? width() - side - column * (side + kSpacing) : column * (side + kSpacing);
        const QRectF chip(x + 1, static_cast<int>(i) / perRow * (side + kSpacing) + 1, side - 2, side - 2);

        QColor background(Colors::kSecondaryBg);
        QColor border(Colors::kSecondaryBorder);
        QColor text(Colors::kMutedText);
        QString label = QString::number(i + 1);
        switch (m_steps.at(i)) {
        case Step::Clean:
            background = QColor(Colors::kSuccessBannerBg);
            border = QColor(Colors::kSuccessBannerBorder);
            text = QColor(Colors::kSuccessBannerText);
            label = QStringLiteral("✓");
            break;
        case Step::Missed:
            background = QColor(Colors::kErrorBannerBg);
            border = QColor(Colors::kErrorBannerBorder);
            text = QColor(Colors::kErrorBannerText);
            label = QStringLiteral("×");
            break;
        case Step::Current:
            background = QColor(Colors::kInfoBannerBg);
            border = QColor(Colors::kPrimaryBg);
            text = QColor(Colors::kInfoBannerText);
            break;
        case Step::Upcoming:
            break;
        }
        painter.setPen(QPen(border, m_steps.at(i) == Step::Current ? 2 : 1));
        painter.setBrush(background);
        painter.drawRoundedRect(chip, 4, 4);
        painter.setPen(text);
        painter.drawText(chip, Qt::AlignCenter, label);
    }
}
