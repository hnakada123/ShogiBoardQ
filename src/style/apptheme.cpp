/// @file apptheme.cpp
/// @brief アプリケーション共通テーマ（全体 QSS・意味論的役割プロパティ）の実装

#include "apptheme.h"
#include "themecolors.h"

#include <QApplication>
#include <QEvent>
#include <QStyle>
#include <QVariant>
#include <QWidget>

#include <cstddef>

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
    {Role::SuccessBanner, QLatin1StringView("successBanner")},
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

struct ColorToken {
    QLatin1StringView key;
    QLatin1StringView value;
};

using namespace Colors;

/// 配色の定数を constexpr の表に入れる。長さを配列から決めるのは、UBSan を付けた GCC が、
/// 1引数の QLatin1StringView の中の「ポインタが空か」の比較を定数式と認めないため
template<std::size_t N>
constexpr QLatin1StringView latin1(const char (&text)[N])
{
    return QLatin1StringView(text, static_cast<qsizetype>(N) - 1);
}

constexpr ColorToken kColorTokens[] = {
    {QLatin1StringView("onSolidText"), latin1(kPrimaryText)},
    {QLatin1StringView("primaryBg"), latin1(kPrimaryBg)},
    {QLatin1StringView("primaryHoverBg"), latin1(kPrimaryHoverBg)},
    {QLatin1StringView("primaryPressedBg"), latin1(kPrimaryPressedBg)},
    {QLatin1StringView("primaryBorder"), latin1(kPrimaryBorder)},
    {QLatin1StringView("primaryText"), latin1(kPrimaryText)},
    {QLatin1StringView("primaryFocusBorder"), latin1(kPrimaryFocusBorder)},
    {QLatin1StringView("primaryDisabledBg"), latin1(kPrimaryDisabledBg)},
    {QLatin1StringView("primaryDisabledText"), latin1(kPrimaryDisabledText)},
    {QLatin1StringView("primaryDisabledBorder"), latin1(kPrimaryDisabledBorder)},

    {QLatin1StringView("secondaryBg"), latin1(kSecondaryBg)},
    {QLatin1StringView("secondaryHoverBg"), latin1(kSecondaryHoverBg)},
    {QLatin1StringView("secondaryPressedBg"), latin1(kSecondaryPressedBg)},
    {QLatin1StringView("secondaryBorder"), latin1(kSecondaryBorder)},
    {QLatin1StringView("secondaryText"), latin1(kSecondaryText)},
    {QLatin1StringView("secondaryFocusBorder"), latin1(kSecondaryFocusBorder)},
    {QLatin1StringView("secondaryDisabledBg"), latin1(kSecondaryDisabledBg)},
    {QLatin1StringView("secondaryDisabledText"), latin1(kSecondaryDisabledText)},
    {QLatin1StringView("secondaryDisabledBorder"), latin1(kSecondaryDisabledBorder)},

    {QLatin1StringView("dangerBg"), latin1(kDangerBg)},
    {QLatin1StringView("dangerHoverBg"), latin1(kDangerHoverBg)},
    {QLatin1StringView("dangerPressedBg"), latin1(kDangerPressedBg)},
    {QLatin1StringView("dangerBorder"), latin1(kDangerBorder)},
    {QLatin1StringView("dangerText"), latin1(kDangerText)},
    {QLatin1StringView("dangerFocusBorder"), latin1(kDangerFocusBorder)},
    {QLatin1StringView("dangerDisabledBg"), latin1(kDangerDisabledBg)},
    {QLatin1StringView("dangerDisabledText"), latin1(kDangerDisabledText)},
    {QLatin1StringView("dangerDisabledBorder"), latin1(kDangerDisabledBorder)},

    {QLatin1StringView("toolBg"), latin1(kToolBg)},
    {QLatin1StringView("toolHoverBg"), latin1(kToolHoverBg)},
    {QLatin1StringView("toolPressedBg"), latin1(kToolPressedBg)},
    {QLatin1StringView("toolBorder"), latin1(kToolBorder)},
    {QLatin1StringView("toolText"), latin1(kToolText)},
    {QLatin1StringView("toolCheckedBg"), latin1(kToolCheckedBg)},
    {QLatin1StringView("toolCheckedText"), latin1(kToolCheckedText)},
    {QLatin1StringView("toolAccentBorder"), latin1(kToolAccentBorder)},
    {QLatin1StringView("toolDisabledBg"), latin1(kToolDisabledBg)},
    {QLatin1StringView("toolDisabledText"), latin1(kToolDisabledText)},
    {QLatin1StringView("toolDisabledBorder"), latin1(kToolDisabledBorder)},

    {QLatin1StringView("menuMainBg"), latin1(kMenuMainBg)},
    {QLatin1StringView("menuMainBorder"), latin1(kMenuMainBorder)},
    {QLatin1StringView("menuMainHoverBg"), latin1(kMenuMainHoverBg)},
    {QLatin1StringView("menuMainHoverBorder"), latin1(kMenuMainHoverBorder)},
    {QLatin1StringView("menuMainPressedBg"), latin1(kMenuMainPressedBg)},
    {QLatin1StringView("menuMainCheckedBg"), latin1(kMenuMainCheckedBg)},
    {QLatin1StringView("menuMainFocusBorder"), latin1(kMenuMainFocusBorder)},
    {QLatin1StringView("menuMainDisabledBg"), latin1(kMenuMainDisabledBg)},
    {QLatin1StringView("menuMainDisabledBorder"), latin1(kMenuMainDisabledBorder)},
    {QLatin1StringView("menuMainDisabledText"), latin1(kMenuMainDisabledText)},
    {QLatin1StringView("menuCheckedText"), latin1(kMenuCheckedText)},

    {QLatin1StringView("menuAddBg"), latin1(kMenuAddBg)},
    {QLatin1StringView("menuAddHoverBg"), latin1(kMenuAddHoverBg)},
    {QLatin1StringView("menuAddDisabledBg"), latin1(kMenuAddDisabledBg)},
    {QLatin1StringView("menuAddDisabledText"), latin1(kMenuAddDisabledText)},

    {QLatin1StringView("menuRemoveBg"), latin1(kMenuRemoveBg)},
    {QLatin1StringView("menuRemoveHoverBg"), latin1(kMenuRemoveHoverBg)},
    {QLatin1StringView("menuRemoveDisabledBg"), latin1(kMenuRemoveDisabledBg)},
    {QLatin1StringView("menuRemoveDisabledText"), latin1(kMenuRemoveDisabledText)},

    {QLatin1StringView("infoBannerBg"), latin1(kInfoBannerBg)},
    {QLatin1StringView("infoBannerText"), latin1(kInfoBannerText)},
    {QLatin1StringView("successBannerBg"), latin1(kSuccessBannerBg)},
    {QLatin1StringView("successBannerBorder"), latin1(kSuccessBannerBorder)},
    {QLatin1StringView("successBannerText"), latin1(kSuccessBannerText)},
    {QLatin1StringView("warningBannerBg"), latin1(kWarningBannerBg)},
    {QLatin1StringView("warningBannerBorder"), latin1(kWarningBannerBorder)},
    {QLatin1StringView("warningBannerText"), latin1(kWarningBannerText)},
    {QLatin1StringView("errorBannerBg"), latin1(kErrorBannerBg)},
    {QLatin1StringView("errorBannerBorder"), latin1(kErrorBannerBorder)},
    {QLatin1StringView("errorBannerText"), latin1(kErrorBannerText)},
    {QLatin1StringView("mutedText"), latin1(kMutedText)},
    {QLatin1StringView("errorText"), latin1(kErrorText)},
    {QLatin1StringView("warningText"), latin1(kWarningText)},
    {QLatin1StringView("successText"), latin1(kSuccessText)},
    {QLatin1StringView("accentText"), latin1(kAccentText)},

    {QLatin1StringView("changedBg"), latin1(kChangedBg)},
    {QLatin1StringView("changedBorder"), latin1(kChangedBorder)},
    {QLatin1StringView("changedSoftBorder"), latin1(kChangedSoftBorder)},
    {QLatin1StringView("changedText"), latin1(kChangedText)},
    {QLatin1StringView("changedHoverBg"), latin1(kChangedHoverBg)},
    {QLatin1StringView("cautionPillBg"), latin1(kCautionPillBg)},
    {QLatin1StringView("cautionPillText"), latin1(kCautionPillText)},
    {QLatin1StringView("dangerPillBg"), latin1(kDangerPillBg)},
    {QLatin1StringView("dangerPillText"), latin1(kDangerPillText)},
    {QLatin1StringView("subtleBoxBg"), latin1(kSubtleBoxBg)},
    {QLatin1StringView("subtleBoxBorder"), latin1(kSubtleBoxBorder)},
    {QLatin1StringView("rowSeparator"), latin1(kRowSeparator)},
};

/// 暗い配色で、明るさの反転（shade）によらずに決める色。白い文字を載せる濃い地は、どちらの配色でも同じにする
constexpr ColorToken kDarkTokens[] = {
    {QLatin1StringView("onSolidText"), latin1(kPrimaryText)},
    {QLatin1StringView("primaryBg"), latin1(kPrimaryBg)},
    {QLatin1StringView("primaryHoverBg"), latin1(kPrimaryHoverBg)},
    {QLatin1StringView("primaryPressedBg"), latin1(kPrimaryPressedBg)},
    {QLatin1StringView("primaryBorder"), QLatin1StringView("#4a90d9")},
    {QLatin1StringView("primaryText"), latin1(kPrimaryText)},
    {QLatin1StringView("primaryFocusBorder"), QLatin1StringView("#a9d0f7")},
    {QLatin1StringView("primaryDisabledBg"), QLatin1StringView("#333b44")},
    {QLatin1StringView("primaryDisabledText"), QLatin1StringView("#87919b")},
    {QLatin1StringView("primaryDisabledBorder"), QLatin1StringView("#434d57")},
    {QLatin1StringView("menuAddBg"), QLatin1StringView("#2e7d32")},
    {QLatin1StringView("menuAddHoverBg"), QLatin1StringView("#388e3c")},
    {QLatin1StringView("menuAddDisabledText"), QLatin1StringView("#7fae82")},
    {QLatin1StringView("menuRemoveBg"), QLatin1StringView("#c62828")},
    {QLatin1StringView("menuRemoveHoverBg"), QLatin1StringView("#d32f2f")},
    {QLatin1StringView("menuRemoveDisabledText"), QLatin1StringView("#c08a8a")},
    {QLatin1StringView("changedBorder"), latin1(kChangedBorder)},
    {QLatin1StringView("dangerPillBg"), latin1(kDangerPillBg)},
    {QLatin1StringView("dangerPillText"), latin1(kDangerPillText)},
};

// sbq_style は shogiboardq.qrc をリンクしない静的ライブラリのため、
// QSS テンプレートは宣言的 raw string リテラルとして保持し、名前付きトークン {{key}} を 1 パス展開する。
constexpr QLatin1StringView kStyleSheetTemplate = QLatin1StringView(R"qss(
/* ---- QDialogButtonBox ---- */
QDialogButtonBox QPushButton {
  background-color: {{secondaryBg}}; color: {{secondaryText}}; border: 1px solid {{secondaryBorder}};
  border-radius: 3px; padding: 5px 12px; min-width: 70px;
}
QDialogButtonBox QPushButton:hover { background-color: {{secondaryHoverBg}}; }
QDialogButtonBox QPushButton:pressed { background-color: {{secondaryPressedBg}}; }
QDialogButtonBox QPushButton:focus { border: 1px solid {{secondaryFocusBorder}}; }
QDialogButtonBox QPushButton:disabled {
  background-color: {{secondaryDisabledBg}}; color: {{secondaryDisabledText}}; border: 1px solid {{secondaryDisabledBorder}};
}
QDialogButtonBox QPushButton:default {
  background-color: {{primaryBg}}; color: {{primaryText}}; border: 1px solid {{primaryBorder}};
}
QDialogButtonBox QPushButton:default:hover { background-color: {{primaryHoverBg}}; }
QDialogButtonBox QPushButton:default:pressed { background-color: {{primaryPressedBg}}; }
QDialogButtonBox QPushButton:default:disabled {
  background-color: {{primaryDisabledBg}}; color: {{primaryDisabledText}}; border: 1px solid {{primaryDisabledBorder}};
}

/* ---- Action Buttons (primary / secondary / danger) ---- */
QPushButton[sbqRole="primary"], QToolButton[sbqRole="primary"], QDialogButtonBox QPushButton[sbqRole="primary"] {
  background-color: {{primaryBg}}; color: {{primaryText}}; border: 1px solid {{primaryBorder}}; border-radius: 3px; padding: 5px 12px;
}
QPushButton[sbqRole="primary"]:hover, QToolButton[sbqRole="primary"]:hover, QDialogButtonBox QPushButton[sbqRole="primary"]:hover {
  background-color: {{primaryHoverBg}};
}
QPushButton[sbqRole="primary"]:pressed, QToolButton[sbqRole="primary"]:pressed, QDialogButtonBox QPushButton[sbqRole="primary"]:pressed {
  background-color: {{primaryPressedBg}};
}
QPushButton[sbqRole="primary"]:focus, QToolButton[sbqRole="primary"]:focus, QDialogButtonBox QPushButton[sbqRole="primary"]:focus {
  border: 1px solid {{primaryFocusBorder}};
}
QPushButton[sbqRole="primary"]:disabled, QToolButton[sbqRole="primary"]:disabled, QDialogButtonBox QPushButton[sbqRole="primary"]:disabled {
  background-color: {{primaryDisabledBg}}; color: {{primaryDisabledText}}; border: 1px solid {{primaryDisabledBorder}};
}

QPushButton[sbqRole="secondary"], QToolButton[sbqRole="secondary"], QDialogButtonBox QPushButton[sbqRole="secondary"] {
  background-color: {{secondaryBg}}; color: {{secondaryText}}; border: 1px solid {{secondaryBorder}}; border-radius: 3px; padding: 5px 12px;
}
QPushButton[sbqRole="secondary"]:hover, QToolButton[sbqRole="secondary"]:hover, QDialogButtonBox QPushButton[sbqRole="secondary"]:hover {
  background-color: {{secondaryHoverBg}};
}
QPushButton[sbqRole="secondary"]:pressed, QToolButton[sbqRole="secondary"]:pressed, QDialogButtonBox QPushButton[sbqRole="secondary"]:pressed {
  background-color: {{secondaryPressedBg}};
}
QPushButton[sbqRole="secondary"]:focus, QToolButton[sbqRole="secondary"]:focus, QDialogButtonBox QPushButton[sbqRole="secondary"]:focus {
  border: 1px solid {{secondaryFocusBorder}};
}
QPushButton[sbqRole="secondary"]:disabled, QToolButton[sbqRole="secondary"]:disabled, QDialogButtonBox QPushButton[sbqRole="secondary"]:disabled {
  background-color: {{secondaryDisabledBg}}; color: {{secondaryDisabledText}}; border: 1px solid {{secondaryDisabledBorder}};
}

QPushButton[sbqRole="danger"], QToolButton[sbqRole="danger"], QDialogButtonBox QPushButton[sbqRole="danger"] {
  background-color: {{dangerBg}}; color: {{dangerText}}; border: 1px solid {{dangerBorder}}; border-radius: 3px; padding: 4px 12px;
}
QPushButton[sbqRole="danger"]:hover, QToolButton[sbqRole="danger"]:hover, QDialogButtonBox QPushButton[sbqRole="danger"]:hover {
  background-color: {{dangerHoverBg}};
}
QPushButton[sbqRole="danger"]:pressed, QToolButton[sbqRole="danger"]:pressed, QDialogButtonBox QPushButton[sbqRole="danger"]:pressed {
  background-color: {{dangerPressedBg}};
}
QPushButton[sbqRole="danger"]:checked, QToolButton[sbqRole="danger"]:checked {
  background-color: {{dangerPressedBg}};
}
QPushButton[sbqRole="danger"]:focus, QToolButton[sbqRole="danger"]:focus, QDialogButtonBox QPushButton[sbqRole="danger"]:focus {
  border: 1px solid {{dangerFocusBorder}};
}
QPushButton[sbqRole="danger"]:disabled, QToolButton[sbqRole="danger"]:disabled, QDialogButtonBox QPushButton[sbqRole="danger"]:disabled {
  background-color: {{dangerDisabledBg}}; color: {{dangerDisabledText}}; border: 1px solid {{dangerDisabledBorder}};
}

/* ---- Panel Tool Buttons ---- */
QPushButton[sbqRole="panelTool"], QToolButton[sbqRole="panelTool"],
QWidget[sbqRole="panelToolBar"] QPushButton, QWidget[sbqRole="panelToolBar"] QToolButton,
QPushButton[sbqRole="panelToolPadded"], QToolButton[sbqRole="panelToolPadded"],
QPushButton[sbqRole="panelToolCompact"], QToolButton[sbqRole="panelToolCompact"],
QPushButton[sbqRole="panelToolMenu"], QToolButton[sbqRole="panelToolMenu"],
QPushButton[sbqRole="collapsibleToggle"] {
  background-color: {{toolBg}}; color: {{toolText}}; border: 1px solid {{toolBorder}}; border-radius: 3px; padding: 0px;
}
QPushButton[sbqRole="panelTool"]:hover, QToolButton[sbqRole="panelTool"]:hover,
QWidget[sbqRole="panelToolBar"] QPushButton:hover, QWidget[sbqRole="panelToolBar"] QToolButton:hover,
QPushButton[sbqRole="panelToolPadded"]:hover, QToolButton[sbqRole="panelToolPadded"]:hover,
QPushButton[sbqRole="panelToolCompact"]:hover, QToolButton[sbqRole="panelToolCompact"]:hover,
QPushButton[sbqRole="panelToolMenu"]:hover, QToolButton[sbqRole="panelToolMenu"]:hover,
QPushButton[sbqRole="collapsibleToggle"]:hover {
  background-color: {{toolHoverBg}};
}
QPushButton[sbqRole="panelTool"]:pressed, QToolButton[sbqRole="panelTool"]:pressed,
QWidget[sbqRole="panelToolBar"] QPushButton:pressed, QWidget[sbqRole="panelToolBar"] QToolButton:pressed,
QPushButton[sbqRole="panelToolPadded"]:pressed, QToolButton[sbqRole="panelToolPadded"]:pressed,
QPushButton[sbqRole="panelToolCompact"]:pressed, QToolButton[sbqRole="panelToolCompact"]:pressed,
QPushButton[sbqRole="panelToolMenu"]:pressed, QToolButton[sbqRole="panelToolMenu"]:pressed,
QPushButton[sbqRole="collapsibleToggle"]:pressed {
  background-color: {{toolPressedBg}};
}
QPushButton[sbqRole="panelTool"]:checked, QToolButton[sbqRole="panelTool"]:checked,
QWidget[sbqRole="panelToolBar"] QPushButton:checked, QWidget[sbqRole="panelToolBar"] QToolButton:checked,
QPushButton[sbqRole="panelToolPadded"]:checked, QToolButton[sbqRole="panelToolPadded"]:checked,
QPushButton[sbqRole="panelToolCompact"]:checked, QToolButton[sbqRole="panelToolCompact"]:checked,
QPushButton[sbqRole="panelToolMenu"]:checked, QToolButton[sbqRole="panelToolMenu"]:checked,
QPushButton[sbqRole="collapsibleToggle"]:checked {
  background-color: {{toolCheckedBg}}; color: {{toolCheckedText}}; border: 1px solid {{toolAccentBorder}};
}
QPushButton[sbqRole="panelTool"]:focus, QToolButton[sbqRole="panelTool"]:focus,
QWidget[sbqRole="panelToolBar"] QPushButton:focus, QWidget[sbqRole="panelToolBar"] QToolButton:focus,
QPushButton[sbqRole="panelToolPadded"]:focus, QToolButton[sbqRole="panelToolPadded"]:focus,
QPushButton[sbqRole="panelToolCompact"]:focus, QToolButton[sbqRole="panelToolCompact"]:focus,
QPushButton[sbqRole="panelToolMenu"]:focus, QToolButton[sbqRole="panelToolMenu"]:focus,
QPushButton[sbqRole="collapsibleToggle"]:focus {
  border: 1px solid {{toolAccentBorder}};
}
QPushButton[sbqRole="panelTool"]:disabled, QToolButton[sbqRole="panelTool"]:disabled,
QWidget[sbqRole="panelToolBar"] QPushButton:disabled, QWidget[sbqRole="panelToolBar"] QToolButton:disabled,
QPushButton[sbqRole="panelToolPadded"]:disabled, QToolButton[sbqRole="panelToolPadded"]:disabled,
QPushButton[sbqRole="panelToolCompact"]:disabled, QToolButton[sbqRole="panelToolCompact"]:disabled,
QPushButton[sbqRole="panelToolMenu"]:disabled, QToolButton[sbqRole="panelToolMenu"]:disabled,
QPushButton[sbqRole="collapsibleToggle"]:disabled {
  background-color: {{toolDisabledBg}}; color: {{toolDisabledText}}; border: 1px solid {{toolDisabledBorder}};
}
QPushButton[sbqRole="panelToolPadded"], QToolButton[sbqRole="panelToolPadded"],
QPushButton[sbqRole="panelToolMenu"], QToolButton[sbqRole="panelToolMenu"] { padding: 3px 8px; }
QPushButton[sbqRole="panelToolCompact"], QToolButton[sbqRole="panelToolCompact"] { padding: 4px 6px; }
QToolButton[sbqRole="panelToolMenu"]::menu-indicator { image: none; width: 0px; }
QPushButton[sbqRole="collapsibleToggle"] { text-align: left; padding: 10px 14px; font-weight: bold; }

QPushButton[sbqRole="optionToggle"] {
  border: 1px solid #a8c8e8; border-radius: 4px; padding: 8px 16px;
  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f8fbfe, stop:1 #e8f2fc);
  color: #1a5276;
}
QPushButton[sbqRole="optionToggle"]:hover {
  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e8f2fc, stop:1 #d4e9f7);
}
QPushButton[sbqRole="optionToggle"]:checked {
  border: none;
  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4a9eff, stop:1 #2d7dd2);
  color: {{onSolidText}}; font-weight: bold;
}
QPushButton[sbqRole="optionToggle"]:focus { border: 1px solid {{toolAccentBorder}}; }

/* ---- Menu Window & Semantic Labels ---- */
QPushButton[sbqRole="menuMain"], QToolButton[sbqRole="menuMain"] {
  border: 1px solid {{menuMainBorder}}; border-radius: 6px; background-color: {{menuMainBg}}; color: {{secondaryText}}; padding: 4px;
}
QPushButton[sbqRole="menuMain"]:hover, QToolButton[sbqRole="menuMain"]:hover {
  background-color: {{menuMainHoverBg}}; border-color: {{menuMainHoverBorder}};
}
QPushButton[sbqRole="menuMain"]:pressed, QToolButton[sbqRole="menuMain"]:pressed {
  background-color: {{menuMainPressedBg}};
}
QPushButton[sbqRole="menuMain"]:checked, QToolButton[sbqRole="menuMain"]:checked {
  background-color: {{menuMainCheckedBg}}; border-color: {{menuMainFocusBorder}};
}
QPushButton[sbqRole="menuMain"]:focus, QToolButton[sbqRole="menuMain"]:focus {
  border-color: {{menuMainFocusBorder}};
}
QPushButton[sbqRole="menuMain"]:disabled, QToolButton[sbqRole="menuMain"]:disabled {
  background-color: {{menuMainDisabledBg}}; border-color: {{menuMainDisabledBorder}}; color: {{menuMainDisabledText}};
}

QPushButton[sbqRole="menuAdd"], QToolButton[sbqRole="menuAdd"] {
  border: 1px solid {{menuAddBg}}; border-radius: 9px; background-color: {{menuAddBg}};
  color: {{onSolidText}}; font-weight: bold; font-size: 12px;
}
QPushButton[sbqRole="menuAdd"]:hover, QToolButton[sbqRole="menuAdd"]:hover { background-color: {{menuAddHoverBg}}; }
QPushButton[sbqRole="menuAdd"]:disabled, QToolButton[sbqRole="menuAdd"]:disabled {
  background-color: {{menuAddDisabledBg}}; color: {{menuAddDisabledText}}; border: 1px solid {{menuAddDisabledBg}};
}
QPushButton[sbqRole="menuRemove"], QToolButton[sbqRole="menuRemove"] {
  border: 1px solid {{menuRemoveBg}}; border-radius: 9px; background-color: {{menuRemoveBg}};
  color: {{onSolidText}}; font-weight: bold; font-size: 12px;
}
QPushButton[sbqRole="menuRemove"]:hover, QToolButton[sbqRole="menuRemove"]:hover { background-color: {{menuRemoveHoverBg}}; }
QPushButton[sbqRole="menuRemove"]:disabled, QToolButton[sbqRole="menuRemove"]:disabled {
  background-color: {{menuRemoveDisabledBg}}; color: {{menuRemoveDisabledText}}; border: 1px solid {{menuRemoveDisabledBg}};
}

QFrame[sbqRole="infoBanner"] {
  background: {{infoBannerBg}}; color: {{infoBannerText}}; border: 1px solid {{infoBannerBg}}; border-radius: 4px;
}
QFrame[sbqRole="infoBanner"] > QLabel { color: {{infoBannerText}}; }
QLabel[sbqRole="infoBanner"] {
  background: {{infoBannerBg}}; color: {{infoBannerText}}; border: none; border-radius: 4px; padding: 10px;
}
QLabel[sbqRole="muted"] { color: {{mutedText}}; }
QLabel[sbqRole="bold"] { font-weight: bold; }
QLabel[sbqRole="accent"] { color: {{accentText}}; }
QLabel[sbqRole="accentBold"] { color: {{accentText}}; font-weight: bold; }
QLabel[sbqRole="warning"] { color: {{warningText}}; }
QLabel[sbqRole="warningBold"] { color: {{warningText}}; font-weight: bold; }
QLabel[sbqRole="successBold"] { color: {{successText}}; font-weight: bold; }
QLabel[sbqRole="error"] { color: {{errorText}}; }
QLabel[sbqRole="errorBold"] { color: {{errorText}}; font-weight: bold; }
QLabel[sbqRole="menuText"] { color: {{secondaryText}}; }
QLabel[sbqRole="menuText"]:disabled { color: {{menuMainDisabledText}}; }
QLabel[sbqRole="menuChecked"] { color: {{menuCheckedText}}; font-weight: bold; }

QFrame[sbqRole="successBanner"] {
  background: {{successBannerBg}}; color: {{successBannerText}}; border: 1px solid {{successBannerBorder}}; border-radius: 4px;
}
QFrame[sbqRole="successBanner"] > QLabel { color: {{successBannerText}}; }
QFrame[sbqRole="warningBanner"] {
  background: {{warningBannerBg}}; color: {{warningBannerText}}; border: 1px solid {{warningBannerBorder}}; border-radius: 4px;
}
QFrame[sbqRole="warningBanner"] > QLabel { color: {{warningBannerText}}; }
QLabel[sbqRole="warningBanner"] {
  background: {{warningBannerBg}}; color: {{warningBannerText}}; border: 1px solid {{warningBannerBorder}}; border-radius: 4px; padding: 10px;
}
QFrame[sbqRole="errorBanner"] {
  background: {{errorBannerBg}}; color: {{errorBannerText}}; border: 1px solid {{errorBannerBorder}}; border-radius: 4px;
}
QFrame[sbqRole="errorBanner"] > QLabel { color: {{errorBannerText}}; }
QLabel[sbqRole="errorBanner"] {
  background: {{errorBannerBg}}; color: {{errorBannerText}}; border: 1px solid {{errorBannerBorder}}; border-radius: 4px; padding: 10px;
}

/* ---- Change Marks & Engine Settings ---- */
QPushButton[sbqRole="segment"] {
  background-color: {{secondaryBg}}; color: {{secondaryText}}; border: 1px solid {{secondaryBorder}}; border-radius: 4px; padding: 6px 10px;
}
QPushButton[sbqRole="segment"]:hover { background-color: {{secondaryHoverBg}}; }
QPushButton[sbqRole="segment"]:focus { border: 1px solid {{secondaryFocusBorder}}; }
QPushButton[sbqRole="segment"]:checked {
  background-color: {{changedBg}}; color: {{changedText}}; border: 1px solid {{changedBorder}}; font-weight: bold;
}
QPushButton[sbqRole="segment"]:disabled {
  background-color: {{secondaryDisabledBg}}; color: {{secondaryDisabledText}}; border: 1px solid {{secondaryDisabledBorder}};
}

QFrame[sbqRole="subtleBox"] { background: {{subtleBoxBg}}; border: 1px solid {{subtleBoxBorder}}; border-radius: 6px; }
QFrame[sbqRole="plainBox"] { background: palette(base); border: 1px solid {{subtleBoxBorder}}; border-radius: 6px; }
QFrame[sbqRole="optionRow"] {
  background: transparent; border: none; border-top: 1px solid {{rowSeparator}}; border-left: 4px solid transparent;
}
QFrame[sbqRole="optionRowChanged"] {
  background: {{changedBg}}; border: none; border-top: 1px solid {{rowSeparator}}; border-left: 4px solid {{changedBorder}};
}
QLabel[sbqRole="changeBadge"] {
  background: {{changedBorder}}; color: {{onSolidText}}; border: 1px solid {{changedBorder}}; border-radius: 3px; padding: 2px 6px; font-weight: bold;
}
QLabel[sbqRole="changeBadgeOutline"] {
  background: palette(base); color: {{changedText}}; border: 1px solid {{changedBorder}}; border-radius: 3px; padding: 2px 6px;
  font-weight: bold;
}
QLabel[sbqRole="cautionPill"] {
  background: {{cautionPillBg}}; color: {{cautionPillText}}; border-radius: 8px; padding: 2px 8px; font-weight: bold;
}
QLabel[sbqRole="dangerPill"] {
  background: {{dangerPillBg}}; color: {{dangerPillText}}; border-radius: 8px; padding: 2px 8px; font-weight: bold;
}
QFrame[sbqRole="changesBar"] { background: {{changedBg}}; border: 1px solid {{changedSoftBorder}}; border-radius: 6px; }
QPushButton[sbqRole="changeChip"] {
  background-color: palette(base); color: {{changedText}}; border: 1px solid {{changedSoftBorder}}; border-radius: 10px; padding: 2px 10px;
}
QPushButton[sbqRole="changeChip"]:hover { background-color: {{changedHoverBg}}; }
QPushButton[sbqRole="changeChip"]:focus { border: 1px solid {{changedBorder}}; }

/* ---- Choice Chips, Link Actions & Player Pills ---- */
QPushButton[sbqRole="choiceChip"] {
  background-color: palette(base); color: {{secondaryText}}; border: 1px solid {{secondaryBorder}}; border-radius: 14px; padding: 3px 12px;
}
QPushButton[sbqRole="choiceChip"]:hover { background-color: {{menuMainHoverBg}}; border-color: {{menuMainHoverBorder}}; }
QPushButton[sbqRole="choiceChip"]:pressed { background-color: {{secondaryPressedBg}}; }
QPushButton[sbqRole="choiceChip"]:focus { border: 1px solid {{secondaryFocusBorder}}; }
QPushButton[sbqRole="choiceChip"]:disabled {
  background-color: {{secondaryDisabledBg}}; color: {{secondaryDisabledText}}; border: 1px solid {{secondaryDisabledBorder}};
}

QPushButton[sbqRole="linkAction"] {
  background-color: transparent; color: {{accentText}}; border: 1px solid transparent; border-radius: 3px; padding: 5px 8px;
}
QPushButton[sbqRole="linkAction"]:hover { background-color: {{secondaryHoverBg}}; }
QPushButton[sbqRole="linkAction"]:pressed { background-color: {{secondaryPressedBg}}; }
QPushButton[sbqRole="linkAction"]:focus { border: 1px solid {{secondaryFocusBorder}}; }
QPushButton[sbqRole="linkAction"]:disabled { color: {{secondaryDisabledText}}; }

QLabel[sbqRole="humanPill"] { background: {{infoBannerBg}}; color: {{menuCheckedText}}; border-radius: 8px; padding: 1px 8px; }
QLabel[sbqRole="enginePill"] { background: {{dangerBg}}; color: {{dangerText}}; border-radius: 8px; padding: 1px 8px; }
)qss");

QString lookupToken(QLatin1StringView key)
{
    if (isDark()) {
        for (const ColorToken& token : kDarkTokens)
            if (token.key == key) return token.value;
    }
    for (const ColorToken& token : kColorTokens)
        if (token.key == key) return themed(token.value);
    Q_ASSERT_X(false, "AppTheme::expandTokens", "Unknown color token in QSS template");
    return {};
}

QString expandTokens(QLatin1StringView tmpl)
{
    QString out;
    out.reserve(tmpl.size());
    qsizetype pos = 0;
    while (pos < tmpl.size()) {
        const qsizetype open = tmpl.indexOf(QLatin1StringView("{{"), pos);
        if (open < 0) {
            out += themed(tmpl.sliced(pos));
            break;
        }
        out += themed(tmpl.sliced(pos, open - pos));
        const qsizetype close = tmpl.indexOf(QLatin1StringView("}}"), open + 2);
        if (close < 0) {
            Q_ASSERT_X(false, "AppTheme::expandTokens", "Unclosed token in QSS template");
            out += tmpl.sliced(open);
            break;
        }
        const QLatin1StringView key = tmpl.sliced(open + 2, close - open - 2);
        out += lookupToken(key);
        pos = close + 2;
    }
    return out;
}

} // namespace

const QString& styleSheet()
{
    static const QString light = isDark() ? QString() : expandTokens(kStyleSheetTemplate);
    static const QString dark = isDark() ? expandTokens(kStyleSheetTemplate) : QString();
    return isDark() ? dark : light;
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
