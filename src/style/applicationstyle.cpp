/// @file applicationstyle.cpp
/// @brief アプリ全体で使うスタイル（Fusion）の実装

#include "applicationstyle.h"

#include "themecolors.h"

#include <QHash>
#include <QIcon>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleOption>

namespace {
// Fusion を包み、内蔵の画像から作るドック／タイトルバーの標準アイコンを使い回し、ダイアログの決定ボタンの列に
// 標準のアイコンを付けないスタイル。ほかはすべて Fusion に任せる。
class ApplicationFusionStyle final : public QProxyStyle
{
public:
    ApplicationFusionStyle()
        : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion")))
    {
    }

    QIcon standardIcon(StandardPixmap standardIcon, const QStyleOption* option,
                       const QWidget* widget) const override
    {
        switch (standardIcon) {
        // QFusionStyle::iconFromTheme が内蔵の画像から作るもの（部品や設定によらない）
        case SP_TitleBarNormalButton:
        case SP_TitleBarMinButton:
        case SP_TitleBarCloseButton:
        case SP_DockWidgetCloseButton: {
            const auto it = m_icons.constFind(standardIcon);
            if (it != m_icons.cend()) return it.value();
            const QIcon icon = QProxyStyle::standardIcon(standardIcon, option, widget);
            m_icons.insert(standardIcon, icon);
            return icon;
        }
        default:
            return QProxyStyle::standardIcon(standardIcon, option, widget);
        }
    }

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* returnData) const override
    {
        // OS のアイコンの色は濃く、青地の「OK」「対局開始」などでは沈んで見えない。文字だけにする
        if (hint == SH_DialogButtonBox_ButtonsHaveIcons) return 0;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override
    {
        if (AppTheme::isDark()) {
            switch (element) {
            case PE_IndicatorCheckBox:
            case PE_IndicatorItemViewItemCheck:
            case PE_IndicatorRadioButton: {
                QStyleOptionButton outlined;
                if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) outlined = *button;
                else outlined.QStyleOption::operator=(*option);
                outlined.palette = outlinedPalette(option->palette);
                QProxyStyle::drawPrimitive(element, &outlined, painter, widget);
                return;
            }
            case PE_FrameLineEdit:
            case PE_PanelLineEdit:
                if (const auto* frame = qstyleoption_cast<const QStyleOptionFrame*>(option)) {
                    QStyleOptionFrame outlined(*frame);
                    outlined.palette = outlinedPalette(option->palette);
                    QProxyStyle::drawPrimitive(element, &outlined, painter, widget);
                    return;
                }
                break;
            default:
                break;
            }
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option, QPainter* painter,
                            const QWidget* widget) const override
    {
        if (AppTheme::isDark()) {
            if (const auto* spinBox = qstyleoption_cast<const QStyleOptionSpinBox*>(option)) {
                QStyleOptionSpinBox outlined(*spinBox);
                outlined.palette = outlinedPalette(option->palette);
                QProxyStyle::drawComplexControl(control, &outlined, painter, widget);
                return;
            }
            if (const auto* comboBox = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
                QStyleOptionComboBox outlined(*comboBox);
                outlined.palette = outlinedPalette(option->palette);
                QProxyStyle::drawComplexControl(control, &outlined, painter, widget);
                return;
            }
        }
        QProxyStyle::drawComplexControl(control, option, painter, widget);
    }

private:
    /// 入力欄・チェックの枠が暗い地の上で見えるパレット。Fusion は枠の色を Window より暗い色から決めるので、
    /// 暗い配色のままでは枠が地に溶ける。Fusion は部品の画像をパレットごとに覚えるので、同じ元には同じものを返す
    QPalette outlinedPalette(const QPalette& source) const
    {
        const qint64 key = source.cacheKey();
        const auto it = m_outlined.constFind(key);
        if (it != m_outlined.cend()) return it.value();
        if (m_outlined.size() >= kMaxOutlinedPalettes) m_outlined.clear();
        QPalette outlined = source;
        outlined.setColor(QPalette::Active, QPalette::Window, QColor(0x86, 0x91, 0x9d));
        outlined.setColor(QPalette::Inactive, QPalette::Window, QColor(0x86, 0x91, 0x9d));
        outlined.setColor(QPalette::Disabled, QPalette::Window, QColor(0x57, 0x60, 0x6a));
        m_outlined.insert(key, outlined);
        return outlined;
    }

    static constexpr qsizetype kMaxOutlinedPalettes = 64;

    mutable QHash<StandardPixmap, QIcon> m_icons;
    mutable QHash<qint64, QPalette> m_outlined;
};
} // namespace

QStyle* ApplicationStyle::create()
{
    return new ApplicationFusionStyle;
}
