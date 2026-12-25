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

constexpr ColorToken kColorTokens[] = {
    {QLatin1StringView("primaryBg"), QLatin1StringView(kPrimaryBg)},
    {QLatin1StringView("primaryHoverBg"), QLatin1StringView(kPrimaryHoverBg)},
    {QLatin1StringView("primaryPressedBg"), QLatin1StringView(kPrimaryPressedBg)},
    {QLatin1StringView("primaryBorder"), QLatin1StringView(kPrimaryBorder)},
    {QLatin1StringView("primaryText"), QLatin1StringView(kPrimaryText)},
    {QLatin1StringView("primaryFocusBorder"), QLatin1StringView(kPrimaryFocusBorder)},
    {QLatin1StringView("primaryDisabledBg"), QLatin1StringView(kPrimaryDisabledBg)},
    {QLatin1StringView("primaryDisabledText"), QLatin1StringView(kPrimaryDisabledText)},
    {QLatin1StringView("primaryDisabledBorder"), QLatin1StringView(kPrimaryDisabledBorder)},

    {QLatin1StringView("secondaryBg"), QLatin1StringView(kSecondaryBg)},
    {QLatin1StringView("secondaryHoverBg"), QLatin1StringView(kSecondaryHoverBg)},
    {QLatin1StringView("secondaryPressedBg"), QLatin1StringView(kSecondaryPressedBg)},
    {QLatin1StringView("secondaryBorder"), QLatin1StringView(kSecondaryBorder)},
    {QLatin1StringView("secondaryText"), QLatin1StringView(kSecondaryText)},
    {QLatin1StringView("secondaryFocusBorder"), QLatin1StringView(kSecondaryFocusBorder)},
    {QLatin1StringView("secondaryDisabledBg"), QLatin1StringView(kSecondaryDisabledBg)},
    {QLatin1StringView("secondaryDisabledText"), QLatin1StringView(kSecondaryDisabledText)},
    {QLatin1StringView("secondaryDisabledBorder"), QLatin1StringView(kSecondaryDisabledBorder)},

    {QLatin1StringView("dangerBg"), QLatin1StringView(kDangerBg)},
    {QLatin1StringView("dangerHoverBg"), QLatin1StringView(kDangerHoverBg)},
    {QLatin1StringView("dangerPressedBg"), QLatin1StringView(kDangerPressedBg)},
    {QLatin1StringView("dangerBorder"), QLatin1StringView(kDangerBorder)},
    {QLatin1StringView("dangerText"), QLatin1StringView(kDangerText)},
    {QLatin1StringView("dangerFocusBorder"), QLatin1StringView(kDangerFocusBorder)},
    {QLatin1StringView("dangerDisabledBg"), QLatin1StringView(kDangerDisabledBg)},
    {QLatin1StringView("dangerDisabledText"), QLatin1StringView(kDangerDisabledText)},
    {QLatin1StringView("dangerDisabledBorder"), QLatin1StringView(kDangerDisabledBorder)},

    {QLatin1StringView("toolBg"), QLatin1StringView(kToolBg)},
    {QLatin1StringView("toolHoverBg"), QLatin1StringView(kToolHoverBg)},
    {QLatin1StringView("toolPressedBg"), QLatin1StringView(kToolPressedBg)},
    {QLatin1StringView("toolBorder"), QLatin1StringView(kToolBorder)},
    {QLatin1StringView("toolText"), QLatin1StringView(kToolText)},
    {QLatin1StringView("toolCheckedBg"), QLatin1StringView(kToolCheckedBg)},
    {QLatin1StringView("toolCheckedText"), QLatin1StringView(kToolCheckedText)},
    {QLatin1StringView("toolAccentBorder"), QLatin1StringView(kToolAccentBorder)},
    {QLatin1StringView("toolDisabledBg"), QLatin1StringView(kToolDisabledBg)},
    {QLatin1StringView("toolDisabledText"), QLatin1StringView(kToolDisabledText)},
    {QLatin1StringView("toolDisabledBorder"), QLatin1StringView(kToolDisabledBorder)},

    {QLatin1StringView("menuMainBg"), QLatin1StringView(kMenuMainBg)},
    {QLatin1StringView("menuMainBorder"), QLatin1StringView(kMenuMainBorder)},
    {QLatin1StringView("menuMainHoverBg"), QLatin1StringView(kMenuMainHoverBg)},
    {QLatin1StringView("menuMainHoverBorder"), QLatin1StringView(kMenuMainHoverBorder)},
    {QLatin1StringView("menuMainPressedBg"), QLatin1StringView(kMenuMainPressedBg)},
    {QLatin1StringView("menuMainCheckedBg"), QLatin1StringView(kMenuMainCheckedBg)},
    {QLatin1StringView("menuMainFocusBorder"), QLatin1StringView(kMenuMainFocusBorder)},
    {QLatin1StringView("menuMainDisabledBg"), QLatin1StringView(kMenuMainDisabledBg)},
    {QLatin1StringView("menuMainDisabledBorder"), QLatin1StringView(kMenuMainDisabledBorder)},
    {QLatin1StringView("menuMainDisabledText"), QLatin1StringView(kMenuMainDisabledText)},
    {QLatin1StringView("menuCheckedText"), QLatin1StringView(kMenuCheckedText)},

    {QLatin1StringView("menuAddBg"), QLatin1StringView(kMenuAddBg)},
    {QLatin1StringView("menuAddHoverBg"), QLatin1StringView(kMenuAddHoverBg)},
    {QLatin1StringView("menuAddDisabledBg"), QLatin1StringView(kMenuAddDisabledBg)},
    {QLatin1StringView("menuAddDisabledText"), QLatin1StringView(kMenuAddDisabledText)},

    {QLatin1StringView("menuRemoveBg"), QLatin1StringView(kMenuRemoveBg)},
    {QLatin1StringView("menuRemoveHoverBg"), QLatin1StringView(kMenuRemoveHoverBg)},
    {QLatin1StringView("menuRemoveDisabledBg"), QLatin1StringView(kMenuRemoveDisabledBg)},
    {QLatin1StringView("menuRemoveDisabledText"), QLatin1StringView(kMenuRemoveDisabledText)},

    {QLatin1StringView("infoBannerBg"), QLatin1StringView(kInfoBannerBg)},
    {QLatin1StringView("infoBannerText"), QLatin1StringView(kInfoBannerText)},
    {QLatin1StringView("successBannerBg"), QLatin1StringView(kSuccessBannerBg)},
    {QLatin1StringView("successBannerBorder"), QLatin1StringView(kSuccessBannerBorder)},
    {QLatin1StringView("successBannerText"), QLatin1StringView(kSuccessBannerText)},
    {QLatin1StringView("warningBannerBg"), QLatin1StringView(kWarningBannerBg)},
    {QLatin1StringView("warningBannerBorder"), QLatin1StringView(kWarningBannerBorder)},
    {QLatin1StringView("warningBannerText"), QLatin1StringView(kWarningBannerText)},
    {QLatin1StringView("errorBannerBg"), QLatin1StringView(kErrorBannerBg)},
    {QLatin1StringView("errorBannerBorder"), QLatin1StringView(kErrorBannerBorder)},
    {QLatin1StringView("errorBannerText"), QLatin1StringView(kErrorBannerText)},
    {QLatin1StringView("mutedText"), QLatin1StringView(kMutedText)},
    {QLatin1StringView("errorText"), QLatin1StringView(kErrorText)},
    {QLatin1StringView("warningText"), QLatin1StringView(kWarningText)},
    {QLatin1StringView("successText"), QLatin1StringView(kSuccessText)},
    {QLatin1StringView("accentText"), QLatin1StringView(kAccentText)},

    {QLatin1StringView("changedBg"), QLatin1StringView(kChangedBg)},
    {QLatin1StringView("changedBorder"), QLatin1StringView(kChangedBorder)},
    {QLatin1StringView("changedSoftBorder"), QLatin1StringView(kChangedSoftBorder)},
    {QLatin1StringView("changedText"), QLatin1StringView(kChangedText)},
    {QLatin1StringView("changedHoverBg"), QLatin1StringView(kChangedHoverBg)},
    {QLatin1StringView("cautionPillBg"), QLatin1StringView(kCautionPillBg)},
    {QLatin1StringView("cautionPillText"), QLatin1StringView(kCautionPillText)},
    {QLatin1StringView("dangerPillBg"), QLatin1StringView(kDangerPillBg)},
    {QLatin1StringView("dangerPillText"), QLatin1StringView(kDangerPillText)},
    {QLatin1StringView("subtleBoxBg"), QLatin1StringView(kSubtleBoxBg)},
    {QLatin1StringView("subtleBoxBorder"), QLatin1StringView(kSubtleBoxBorder)},
    {QLatin1StringView("rowSeparator"), QLatin1StringView(kRowSeparator)},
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
  color: #ffffff; font-weight: bold;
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
  color: #ffffff; font-weight: bold; font-size: 12px;
}
QPushButton[sbqRole="menuAdd"]:hover, QToolButton[sbqRole="menuAdd"]:hover { background-color: {{menuAddHoverBg}}; }
QPushButton[sbqRole="menuAdd"]:disabled, QToolButton[sbqRole="menuAdd"]:disabled {
  background-color: {{menuAddDisabledBg}}; color: {{menuAddDisabledText}}; border: 1px solid {{menuAddDisabledBg}};
}
QPushButton[sbqRole="menuRemove"], QToolButton[sbqRole="menuRemove"] {
  border: 1px solid {{menuRemoveBg}}; border-radius: 9px; background-color: {{menuRemoveBg}};
  color: #ffffff; font-weight: bold; font-size: 12px;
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
  background: {{changedBorder}}; color: #ffffff; border: 1px solid {{changedBorder}}; border-radius: 3px; padding: 2px 6px; font-weight: bold;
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

QLatin1StringView lookupToken(QLatin1StringView key)
{
    for (const ColorToken& token : kColorTokens) {
        if (token.key == key) return token.value;
    }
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
            out += tmpl.sliced(pos);
            break;
        }
        out += tmpl.sliced(pos, open - pos);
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
    static const QString css = expandTokens(kStyleSheetTemplate);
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
