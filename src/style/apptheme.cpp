/// @file apptheme.cpp
/// @brief アプリケーション共通テーマ（全体 QSS・意味論的役割プロパティ）の実装

#include "apptheme.h"

#include <QApplication>
#include <QEvent>
#include <QStyle>
#include <QVariant>
#include <QWidget>

namespace AppTheme {

namespace {

constexpr char kAppliedProperty[] = "_sbq_appThemeApplied";

struct RoleEntry {
    Role role;
    QLatin1StringView name;
};

constexpr RoleEntry kRoleTable[] = {
    {Role::None, QLatin1StringView("")},
    {Role::PrimaryAction, QLatin1StringView("primary")},
    {Role::SecondaryAction, QLatin1StringView("secondary")},
    {Role::DangerAction, QLatin1StringView("danger")},
    {Role::PanelTool, QLatin1StringView("panelTool")},
    {Role::PanelToolBar, QLatin1StringView("panelToolBar")},
    {Role::PanelToolPadded, QLatin1StringView("panelToolPadded")},
    {Role::PanelToolCompact, QLatin1StringView("panelToolCompact")},
    {Role::PanelToolMenu, QLatin1StringView("panelToolMenu")},
    {Role::CollapsibleToggle, QLatin1StringView("collapsibleToggle")},
    {Role::OptionToggle, QLatin1StringView("optionToggle")},
    {Role::MenuMain, QLatin1StringView("menuMain")},
    {Role::MenuAdd, QLatin1StringView("menuAdd")},
    {Role::MenuRemove, QLatin1StringView("menuRemove")},
    {Role::InfoBanner, QLatin1StringView("infoBanner")},
    {Role::WarningBanner, QLatin1StringView("warningBanner")},
    {Role::ErrorBanner, QLatin1StringView("errorBanner")},
    {Role::MutedText, QLatin1StringView("muted")},
    {Role::BoldText, QLatin1StringView("bold")},
    {Role::AccentText, QLatin1StringView("accent")},
    {Role::AccentBoldText, QLatin1StringView("accentBold")},
    {Role::WarningText, QLatin1StringView("warning")},
    {Role::WarningBoldText, QLatin1StringView("warningBold")},
    {Role::SuccessBoldText, QLatin1StringView("successBold")},
    {Role::ErrorText, QLatin1StringView("error")},
    {Role::ErrorBoldText, QLatin1StringView("errorBold")},
    {Role::MenuText, QLatin1StringView("menuText")},
    {Role::MenuChecked, QLatin1StringView("menuChecked")},
    {Role::SegmentButton, QLatin1StringView("segment")},
    {Role::SubtleBox, QLatin1StringView("subtleBox")},
    {Role::PlainBox, QLatin1StringView("plainBox")},
    {Role::OptionRow, QLatin1StringView("optionRow")},
    {Role::OptionRowChanged, QLatin1StringView("optionRowChanged")},
    {Role::ChangeBadge, QLatin1StringView("changeBadge")},
    {Role::ChangeBadgeOutline, QLatin1StringView("changeBadgeOutline")},
    {Role::CautionPill, QLatin1StringView("cautionPill")},
    {Role::DangerPill, QLatin1StringView("dangerPill")},
    {Role::ChangeChip, QLatin1StringView("changeChip")},
    {Role::ChangesBar, QLatin1StringView("changesBar")},
    {Role::ChoiceChip, QLatin1StringView("choiceChip")},
    {Role::LinkAction, QLatin1StringView("linkAction")},
    {Role::HumanPill, QLatin1StringView("humanPill")},
    {Role::EnginePill, QLatin1StringView("enginePill")},
};

void appendDialogButtonBoxRules(QString& css)
{
    using namespace Colors;
    css += QStringLiteral(
        "QDialogButtonBox QPushButton {"
        "  background-color: %1; color: %2; border: 1px solid %3;"
        "  border-radius: 3px; padding: 5px 12px; min-width: 70px;"
        "}"
        "QDialogButtonBox QPushButton:hover { background-color: %4; }"
        "QDialogButtonBox QPushButton:pressed { background-color: %5; }"
        "QDialogButtonBox QPushButton:focus { border: 1px solid %6; }"
        "QDialogButtonBox QPushButton:disabled {"
        "  background-color: %7; color: %8; border: 1px solid %9;"
        "}")
        .arg(QLatin1String(kSecondaryBg), QLatin1String(kSecondaryText), QLatin1String(kSecondaryBorder),
             QLatin1String(kSecondaryHoverBg), QLatin1String(kSecondaryPressedBg),
             QLatin1String(kSecondaryFocusBorder), QLatin1String(kSecondaryDisabledBg),
             QLatin1String(kSecondaryDisabledText), QLatin1String(kSecondaryDisabledBorder));

    css += QStringLiteral(
        "QDialogButtonBox QPushButton:default {"
        "  background-color: %1; color: %2; border: 1px solid %3;"
        "}"
        "QDialogButtonBox QPushButton:default:hover { background-color: %4; }"
        "QDialogButtonBox QPushButton:default:pressed { background-color: %5; }"
        "QDialogButtonBox QPushButton:default:disabled {"
        "  background-color: %6; color: %7; border: 1px solid %8;"
        "}")
        .arg(QLatin1String(kPrimaryBg), QLatin1String(kPrimaryText), QLatin1String(kPrimaryBorder),
             QLatin1String(kPrimaryHoverBg), QLatin1String(kPrimaryPressedBg),
             QLatin1String(kPrimaryDisabledBg), QLatin1String(kPrimaryDisabledText),
             QLatin1String(kPrimaryDisabledBorder));
}

void appendRoleButtonRule(QString& css, const char* role, const char* bg, const char* fg,
                          const char* border, const char* hoverBg, const char* pressedBg,
                          const char* focusBorder, const char* disabledBg, const char* disabledFg,
                          const char* disabledBorder, const char* padding, bool checkedMatchesPressed)
{
    const QLatin1String r(role);
    const auto sel = [&](const QString& pseudo) {
        return QStringLiteral(
            "QPushButton[sbqRole=\"%1\"]%2, QToolButton[sbqRole=\"%1\"]%2,"
            "QDialogButtonBox QPushButton[sbqRole=\"%1\"]%2")
            .arg(r, pseudo);
    };
    css += sel(QString())
        + QStringLiteral(" { background-color: %1; color: %2; border: 1px solid %3; border-radius: 3px; padding: %4; }")
              .arg(QLatin1String(bg), QLatin1String(fg), QLatin1String(border), QLatin1String(padding));
    css += sel(QStringLiteral(":hover"))
        + QStringLiteral(" { background-color: %1; }").arg(QLatin1String(hoverBg));
    css += sel(QStringLiteral(":pressed"))
        + QStringLiteral(" { background-color: %1; }").arg(QLatin1String(pressedBg));
    if (checkedMatchesPressed) {
        css += QStringLiteral(
            "QPushButton[sbqRole=\"%1\"]:checked, QToolButton[sbqRole=\"%1\"]:checked { background-color: %2; }")
            .arg(r, QLatin1String(pressedBg));
    }
    css += sel(QStringLiteral(":focus"))
        + QStringLiteral(" { border: 1px solid %1; }").arg(QLatin1String(focusBorder));
    css += sel(QStringLiteral(":disabled"))
        + QStringLiteral(" { background-color: %1; color: %2; border: 1px solid %3; }")
              .arg(QLatin1String(disabledBg), QLatin1String(disabledFg), QLatin1String(disabledBorder));
}

void appendActionButtonRules(QString& css)
{
    using namespace Colors;
    appendRoleButtonRule(css, "primary", kPrimaryBg, kPrimaryText, kPrimaryBorder,
                         kPrimaryHoverBg, kPrimaryPressedBg, kPrimaryFocusBorder,
                         kPrimaryDisabledBg, kPrimaryDisabledText, kPrimaryDisabledBorder,
                         "5px 12px", false);
    appendRoleButtonRule(css, "secondary", kSecondaryBg, kSecondaryText, kSecondaryBorder,
                         kSecondaryHoverBg, kSecondaryPressedBg, kSecondaryFocusBorder,
                         kSecondaryDisabledBg, kSecondaryDisabledText, kSecondaryDisabledBorder,
                         "5px 12px", false);
    appendRoleButtonRule(css, "danger", kDangerBg, kDangerText, kDangerBorder,
                         kDangerHoverBg, kDangerPressedBg, kDangerFocusBorder,
                         kDangerDisabledBg, kDangerDisabledText, kDangerDisabledBorder,
                         "4px 12px", true);
}

void appendPanelToolRules(QString& css)
{
    using namespace Colors;
    const auto toolSelectors = [](const QString& pseudo) {
        return QStringLiteral(
            "QPushButton[sbqRole=\"panelTool\"]%1, QToolButton[sbqRole=\"panelTool\"]%1,"
            "QWidget[sbqRole=\"panelToolBar\"] QPushButton%1, QWidget[sbqRole=\"panelToolBar\"] QToolButton%1,"
            "QPushButton[sbqRole=\"panelToolPadded\"]%1, QToolButton[sbqRole=\"panelToolPadded\"]%1,"
            "QPushButton[sbqRole=\"panelToolCompact\"]%1, QToolButton[sbqRole=\"panelToolCompact\"]%1,"
            "QPushButton[sbqRole=\"panelToolMenu\"]%1, QToolButton[sbqRole=\"panelToolMenu\"]%1,"
            "QPushButton[sbqRole=\"collapsibleToggle\"]%1")
            .arg(pseudo);
    };
    css += toolSelectors(QString())
        + QStringLiteral(" { background-color: %1; color: %2; border: 1px solid %3; border-radius: 3px; padding: 0px; }")
              .arg(QLatin1String(kToolBg), QLatin1String(kToolText), QLatin1String(kToolBorder));
    css += toolSelectors(QStringLiteral(":hover"))
        + QStringLiteral(" { background-color: %1; }").arg(QLatin1String(kToolHoverBg));
    css += toolSelectors(QStringLiteral(":pressed"))
        + QStringLiteral(" { background-color: %1; }").arg(QLatin1String(kToolPressedBg));
    css += toolSelectors(QStringLiteral(":checked"))
        + QStringLiteral(" { background-color: %1; color: %2; border: 1px solid %3; }")
              .arg(QLatin1String(kToolCheckedBg), QLatin1String(kToolCheckedText), QLatin1String(kToolAccentBorder));
    css += toolSelectors(QStringLiteral(":focus"))
        + QStringLiteral(" { border: 1px solid %1; }").arg(QLatin1String(kToolAccentBorder));
    css += toolSelectors(QStringLiteral(":disabled"))
        + QStringLiteral(" { background-color: %1; color: %2; border: 1px solid %3; }")
              .arg(QLatin1String(kToolDisabledBg), QLatin1String(kToolDisabledText), QLatin1String(kToolDisabledBorder));

    css += QStringLiteral(
        "QPushButton[sbqRole=\"panelToolPadded\"], QToolButton[sbqRole=\"panelToolPadded\"],"
        "QPushButton[sbqRole=\"panelToolMenu\"], QToolButton[sbqRole=\"panelToolMenu\"] { padding: 3px 8px; }"
        "QPushButton[sbqRole=\"panelToolCompact\"], QToolButton[sbqRole=\"panelToolCompact\"] { padding: 4px 6px; }"
        "QToolButton[sbqRole=\"panelToolMenu\"]::menu-indicator { image: none; width: 0px; }"
        "QPushButton[sbqRole=\"collapsibleToggle\"] { text-align: left; padding: 10px 14px; font-weight: bold; }");

    css += QStringLiteral(
        "QPushButton[sbqRole=\"optionToggle\"] {"
        "  border: 1px solid #a8c8e8; border-radius: 4px; padding: 8px 16px;"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f8fbfe, stop:1 #e8f2fc);"
        "  color: #1a5276;"
        "}"
        "QPushButton[sbqRole=\"optionToggle\"]:hover {"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e8f2fc, stop:1 #d4e9f7);"
        "}"
        "QPushButton[sbqRole=\"optionToggle\"]:checked {"
        "  border: none;"
        "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4a9eff, stop:1 #2d7dd2);"
        "  color: #ffffff; font-weight: bold;"
        "}"
        "QPushButton[sbqRole=\"optionToggle\"]:focus { border: 1px solid %1; }")
        .arg(QLatin1String(kToolAccentBorder));
}

void appendMenuAndLabelRules(QString& css)
{
    using namespace Colors;
    css += QStringLiteral(
        "QPushButton[sbqRole=\"menuMain\"], QToolButton[sbqRole=\"menuMain\"] {"
        "  border: 1px solid %1; border-radius: 6px; background-color: %2; color: %3; padding: 4px;"
        "}"
        "QPushButton[sbqRole=\"menuMain\"]:hover, QToolButton[sbqRole=\"menuMain\"]:hover {"
        "  background-color: %4; border-color: %5;"
        "}"
        "QPushButton[sbqRole=\"menuMain\"]:pressed, QToolButton[sbqRole=\"menuMain\"]:pressed {"
        "  background-color: %6;"
        "}"
        "QPushButton[sbqRole=\"menuMain\"]:checked, QToolButton[sbqRole=\"menuMain\"]:checked {"
        "  background-color: %7; border-color: %8;"
        "}"
        "QPushButton[sbqRole=\"menuMain\"]:focus, QToolButton[sbqRole=\"menuMain\"]:focus {"
        "  border-color: %8;"
        "}"
        "QPushButton[sbqRole=\"menuMain\"]:disabled, QToolButton[sbqRole=\"menuMain\"]:disabled {"
        "  background-color: %9; border-color: %10; color: %11;"
        "}")
        .arg(QLatin1String(kMenuMainBorder), QLatin1String(kMenuMainBg), QLatin1String(kSecondaryText),
             QLatin1String(kMenuMainHoverBg), QLatin1String(kMenuMainHoverBorder),
             QLatin1String(kMenuMainPressedBg), QLatin1String(kMenuMainCheckedBg),
             QLatin1String(kMenuMainFocusBorder), QLatin1String(kMenuMainDisabledBg))
        .arg(QLatin1String(kMenuMainDisabledBorder), QLatin1String(kMenuMainDisabledText));

    css += QStringLiteral(
        "QPushButton[sbqRole=\"menuAdd\"], QToolButton[sbqRole=\"menuAdd\"] {"
        "  border: 1px solid %1; border-radius: 9px; background-color: %1;"
        "  color: #ffffff; font-weight: bold; font-size: 12px;"
        "}"
        "QPushButton[sbqRole=\"menuAdd\"]:hover, QToolButton[sbqRole=\"menuAdd\"]:hover { background-color: %2; }"
        "QPushButton[sbqRole=\"menuAdd\"]:disabled, QToolButton[sbqRole=\"menuAdd\"]:disabled {"
        "  background-color: %3; color: %4; border: 1px solid %3;"
        "}"
        "QPushButton[sbqRole=\"menuRemove\"], QToolButton[sbqRole=\"menuRemove\"] {"
        "  border: 1px solid %5; border-radius: 9px; background-color: %5;"
        "  color: #ffffff; font-weight: bold; font-size: 12px;"
        "}"
        "QPushButton[sbqRole=\"menuRemove\"]:hover, QToolButton[sbqRole=\"menuRemove\"]:hover { background-color: %6; }"
        "QPushButton[sbqRole=\"menuRemove\"]:disabled, QToolButton[sbqRole=\"menuRemove\"]:disabled {"
        "  background-color: %7; color: %8; border: 1px solid %7;"
        "}")
        .arg(QLatin1String(kMenuAddBg), QLatin1String(kMenuAddHoverBg),
             QLatin1String(kMenuAddDisabledBg), QLatin1String(kMenuAddDisabledText),
             QLatin1String(kMenuRemoveBg), QLatin1String(kMenuRemoveHoverBg),
             QLatin1String(kMenuRemoveDisabledBg), QLatin1String(kMenuRemoveDisabledText));

    css += QStringLiteral(
        "QLabel[sbqRole=\"infoBanner\"] { background: %1; color: %2; border-radius: 4px; padding: 10px; }"
        "QLabel[sbqRole=\"muted\"] { color: %3; }"
        "QLabel[sbqRole=\"bold\"] { font-weight: bold; }"
        "QLabel[sbqRole=\"accent\"] { color: %4; }"
        "QLabel[sbqRole=\"accentBold\"] { color: %4; font-weight: bold; }"
        "QLabel[sbqRole=\"warning\"] { color: %5; }"
        "QLabel[sbqRole=\"warningBold\"] { color: %5; font-weight: bold; }"
        "QLabel[sbqRole=\"successBold\"] { color: %6; font-weight: bold; }"
        "QLabel[sbqRole=\"error\"] { color: %7; }"
        "QLabel[sbqRole=\"errorBold\"] { color: %7; font-weight: bold; }"
        "QLabel[sbqRole=\"menuText\"] { color: %8; }"
        "QLabel[sbqRole=\"menuText\"]:disabled { color: %9; }"
        "QLabel[sbqRole=\"menuChecked\"] { color: %10; font-weight: bold; }")
        .arg(QLatin1String(kInfoBannerBg), QLatin1String(kInfoBannerText),
             QLatin1String(kMutedText), QLatin1String(kAccentText),
             QLatin1String(kWarningText), QLatin1String(kSuccessText),
             QLatin1String(kErrorText), QLatin1String(kSecondaryText),
             QLatin1String(kMenuMainDisabledText))
        .arg(QLatin1String(kMenuCheckedText));

    // 文と操作を並べる囲み（QFrame）にも付けられる。余白は囲みの配置で決め、QLabel だけ padding を付ける
    css += QStringLiteral(
        "QFrame[sbqRole=\"warningBanner\"] {"
        "  background: %1; color: %2; border: 1px solid %3; border-radius: 4px;"
        "}"
        "QLabel[sbqRole=\"warningBanner\"] {"
        "  background: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 10px;"
        "}"
        "QLabel[sbqRole=\"errorBanner\"] {"
        "  background: %4; color: %5; border: 1px solid %6; border-radius: 4px; padding: 10px;"
        "}")
        .arg(QLatin1String(kWarningBannerBg), QLatin1String(kWarningBannerText), QLatin1String(kWarningBannerBorder),
             QLatin1String(kErrorBannerBg), QLatin1String(kErrorBannerText), QLatin1String(kErrorBannerBorder));
}

/// 値の変更を示す部品（エンジン設定の変わった行・札・未保存の変更の帯・用途のボタン）
void appendChangeMarkRules(QString& css)
{
    using namespace Colors;
    css += QStringLiteral(
        "QPushButton[sbqRole=\"segment\"] {"
        "  background-color: %1; color: %2; border: 1px solid %3; border-radius: 4px; padding: 6px 10px;"
        "}"
        "QPushButton[sbqRole=\"segment\"]:hover { background-color: %4; }"
        "QPushButton[sbqRole=\"segment\"]:focus { border: 1px solid %5; }"
        "QPushButton[sbqRole=\"segment\"]:checked {"
        "  background-color: %6; color: %7; border: 1px solid %8; font-weight: bold;"
        "}"
        "QPushButton[sbqRole=\"segment\"]:disabled { background-color: %9; color: %10; border: 1px solid %11; }")
        .arg(QLatin1String(kSecondaryBg), QLatin1String(kSecondaryText), QLatin1String(kSecondaryBorder),
             QLatin1String(kSecondaryHoverBg), QLatin1String(kSecondaryFocusBorder),
             QLatin1String(kChangedBg), QLatin1String(kChangedText), QLatin1String(kChangedBorder),
             QLatin1String(kSecondaryDisabledBg))
        .arg(QLatin1String(kSecondaryDisabledText), QLatin1String(kSecondaryDisabledBorder));

    css += QStringLiteral(
        "QFrame[sbqRole=\"subtleBox\"] { background: %1; border: 1px solid %2; border-radius: 6px; }"
        "QFrame[sbqRole=\"plainBox\"] { background: palette(base); border: 1px solid %2; border-radius: 6px; }"
        "QFrame[sbqRole=\"optionRow\"] {"
        "  background: transparent; border: none; border-top: 1px solid %3; border-left: 4px solid transparent;"
        "}"
        "QFrame[sbqRole=\"optionRowChanged\"] {"
        "  background: %4; border: none; border-top: 1px solid %3; border-left: 4px solid %5;"
        "}"
        "QLabel[sbqRole=\"changeBadge\"] {"
        "  background: %5; color: #ffffff; border: 1px solid %5; border-radius: 3px; padding: 2px 6px; font-weight: bold;"
        "}"
        "QLabel[sbqRole=\"changeBadgeOutline\"] {"
        "  background: palette(base); color: %6; border: 1px solid %5; border-radius: 3px; padding: 2px 6px;"
        "  font-weight: bold;"
        "}")
        .arg(QLatin1String(kSubtleBoxBg), QLatin1String(kSubtleBoxBorder), QLatin1String(kRowSeparator),
             QLatin1String(kChangedBg), QLatin1String(kChangedBorder), QLatin1String(kChangedText));

    css += QStringLiteral(
        "QLabel[sbqRole=\"cautionPill\"] {"
        "  background: %1; color: %2; border-radius: 8px; padding: 2px 8px; font-weight: bold;"
        "}"
        "QLabel[sbqRole=\"dangerPill\"] {"
        "  background: %3; color: %4; border-radius: 8px; padding: 2px 8px; font-weight: bold;"
        "}"
        "QFrame[sbqRole=\"changesBar\"] { background: %5; border: 1px solid %6; border-radius: 6px; }"
        "QPushButton[sbqRole=\"changeChip\"] {"
        "  background-color: palette(base); color: %7; border: 1px solid %6; border-radius: 10px; padding: 2px 10px;"
        "}"
        "QPushButton[sbqRole=\"changeChip\"]:hover { background-color: %8; }"
        "QPushButton[sbqRole=\"changeChip\"]:focus { border: 1px solid %9; }")
        .arg(QLatin1String(kCautionPillBg), QLatin1String(kCautionPillText),
             QLatin1String(kDangerPillBg), QLatin1String(kDangerPillText),
             QLatin1String(kChangedBg), QLatin1String(kChangedSoftBorder), QLatin1String(kChangedText),
             QLatin1String(kChangedHoverBg), QLatin1String(kChangedBorder));
}

/// 対局開始ダイアログの部品（よく使う設定の丸いボタン・目立たせない補助操作・対局者の種類の札）
void appendChoiceRules(QString& css)
{
    using namespace Colors;
    css += QStringLiteral(
        "QPushButton[sbqRole=\"choiceChip\"] {"
        "  background-color: palette(base); color: %1; border: 1px solid %2; border-radius: 14px; padding: 3px 12px;"
        "}"
        "QPushButton[sbqRole=\"choiceChip\"]:hover { background-color: %3; border-color: %4; }"
        "QPushButton[sbqRole=\"choiceChip\"]:pressed { background-color: %5; }"
        "QPushButton[sbqRole=\"choiceChip\"]:focus { border: 1px solid %6; }"
        "QPushButton[sbqRole=\"choiceChip\"]:disabled { background-color: %7; color: %8; border: 1px solid %9; }")
        .arg(QLatin1String(kSecondaryText), QLatin1String(kSecondaryBorder), QLatin1String(kMenuMainHoverBg),
             QLatin1String(kMenuMainHoverBorder), QLatin1String(kSecondaryPressedBg),
             QLatin1String(kSecondaryFocusBorder), QLatin1String(kSecondaryDisabledBg),
             QLatin1String(kSecondaryDisabledText), QLatin1String(kSecondaryDisabledBorder));

    css += QStringLiteral(
        "QPushButton[sbqRole=\"linkAction\"] {"
        "  background-color: transparent; color: %1; border: 1px solid transparent; border-radius: 3px; padding: 5px 8px;"
        "}"
        "QPushButton[sbqRole=\"linkAction\"]:hover { background-color: %2; }"
        "QPushButton[sbqRole=\"linkAction\"]:pressed { background-color: %3; }"
        "QPushButton[sbqRole=\"linkAction\"]:focus { border: 1px solid %4; }"
        "QPushButton[sbqRole=\"linkAction\"]:disabled { color: %5; }")
        .arg(QLatin1String(kAccentText), QLatin1String(kSecondaryHoverBg), QLatin1String(kSecondaryPressedBg),
             QLatin1String(kSecondaryFocusBorder), QLatin1String(kSecondaryDisabledText));

    css += QStringLiteral(
        "QLabel[sbqRole=\"humanPill\"] { background: %1; color: %2; border-radius: 8px; padding: 1px 8px; }"
        "QLabel[sbqRole=\"enginePill\"] { background: %3; color: %4; border-radius: 8px; padding: 1px 8px; }")
        .arg(QLatin1String(kInfoBannerBg), QLatin1String(kMenuCheckedText),
             QLatin1String(kDangerBg), QLatin1String(kDangerText));
}

QString buildStyleSheet()
{
    QString css;
    css.reserve(8192);
    appendDialogButtonBoxRules(css);
    appendActionButtonRules(css);
    appendPanelToolRules(css);
    appendMenuAndLabelRules(css);
    appendChangeMarkRules(css);
    appendChoiceRules(css);
    return css;
}

} // namespace

const QString& styleSheet()
{
    static const QString css = buildStyleSheet();
    return css;
}

void apply(QApplication* app)
{
    if (!app) return;
    if (app->property(kAppliedProperty).toBool()) return;
    app->setProperty(kAppliedProperty, true);
    const QString existing = app->styleSheet();
    app->setStyleSheet(existing.isEmpty() ? styleSheet() : existing + QLatin1Char('\n') + styleSheet());
}

void ensureApplied()
{
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
        apply(app);
    }
}

QLatin1StringView roleName(Role role)
{
    for (const auto& entry : kRoleTable) {
        if (entry.role == role) return entry.name;
    }
    return {};
}

void setRole(QWidget* widget, Role role)
{
    if (!widget) return;
    ensureApplied();
    const QLatin1StringView target = roleName(role);
    const QVariant current = widget->property(kRoleProperty);
    if (target.isEmpty()) {
        if (!current.isValid() || current.toString().isEmpty()) return;
        widget->setProperty(kRoleProperty, QVariant());
    } else {
        if (current.toString() == target) return;
        widget->setProperty(kRoleProperty, QString(target));
    }
    if (widget->testAttribute(Qt::WA_WState_Polished)) {
        // スタイルシートは前に磨いたときの書体を覚えていて、磨き直すとそれに戻す。後から付けた大きさ
        // （ダイアログの A-/A+ の DialogFontScale など）を失わないよう、磨き直した後で前の大きさにする
        const bool ownFont = widget->testAttribute(Qt::WA_SetFont);
        const qreal pointSize = widget->font().pointSizeF();
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        if (ownFont && pointSize > 0 && widget->font().pointSizeF() != pointSize) {
            QFont font = widget->font();
            font.setPointSizeF(pointSize);
            widget->setFont(font);
        }
        // QWidget::setStyleSheet と同じく StyleChange も送る。磨き直すだけでは、ラベルなど QFrame の枠の幅
        // （役割の padding・border）と大きさの見積もりが前の役割のまま残る（スクロール領域の中の部品は
        // setupUi の時点で磨かれるので、作った直後に役割を付けても同じ）
        QEvent styleChange(QEvent::StyleChange);
        QCoreApplication::sendEvent(widget, &styleChange);
        widget->update();
    }
}

Role roleOf(const QWidget* widget)
{
    if (!widget) return Role::None;
    const QVariant prop = widget->property(kRoleProperty);
    if (!prop.isValid()) return Role::None;
    const QString value = prop.toString();
    if (value.isEmpty()) return Role::None;
    for (const auto& entry : kRoleTable) {
        if (entry.name == value) return entry.role;
    }
    return Role::None;
}

bool hasRole(const QWidget* widget)
{
    return roleOf(widget) != Role::None;
}

} // namespace AppTheme
