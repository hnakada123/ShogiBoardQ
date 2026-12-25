/// @file apptheme.h
/// @brief アプリケーション共通テーマ（カラートークン・全体 QSS・意味論的役割プロパティ）

#ifndef APPTHEME_H
#define APPTHEME_H

#include <QLatin1StringView>
#include <QString>

class QApplication;
class QWidget;

namespace AppTheme {

/// ウィジェットの意味論的役割を保持する Qt 動的プロパティ名
inline constexpr char kRoleProperty[] = "sbqRole";
/// ダイアログ文字サイズ自動スケーリングの対象外を示す Qt 動的プロパティ名
inline constexpr char kFontScaleExcludedProperty[] = "dialogFontScaleExcluded";

/// アプリ共通カラートークン
namespace Colors {
inline constexpr char kPrimaryBg[] = "#1976d2";
inline constexpr char kPrimaryHoverBg[] = "#1e88e5";
inline constexpr char kPrimaryPressedBg[] = "#1565c0";
inline constexpr char kPrimaryBorder[] = "#1565c0";
inline constexpr char kPrimaryText[] = "#ffffff";
inline constexpr char kPrimaryFocusBorder[] = "#0d47a1";
inline constexpr char kPrimaryDisabledBg[] = "#b0bec5";
inline constexpr char kPrimaryDisabledText[] = "#eceff1";
inline constexpr char kPrimaryDisabledBorder[] = "#90a4ae";

inline constexpr char kSecondaryBg[] = "#f7f8fa";
inline constexpr char kSecondaryHoverBg[] = "#edf2f7";
inline constexpr char kSecondaryPressedBg[] = "#dce7f1";
inline constexpr char kSecondaryBorder[] = "#cbd3dc";
inline constexpr char kSecondaryText[] = "#344351";
inline constexpr char kSecondaryFocusBorder[] = "#52799c";
inline constexpr char kSecondaryDisabledBg[] = "#f3f4f5";
inline constexpr char kSecondaryDisabledText[] = "#919ba5";
inline constexpr char kSecondaryDisabledBorder[] = "#e0e5eb";

inline constexpr char kDangerBg[] = "#fff3e0";
inline constexpr char kDangerHoverBg[] = "#ffe0b2";
inline constexpr char kDangerPressedBg[] = "#ffcc80";
inline constexpr char kDangerBorder[] = "#ffcc80";
inline constexpr char kDangerText[] = "#4e342e";
inline constexpr char kDangerFocusBorder[] = "#e65100";
inline constexpr char kDangerDisabledBg[] = "#f5f5f5";
inline constexpr char kDangerDisabledText[] = "#9e9e9e";
inline constexpr char kDangerDisabledBorder[] = "#e0e0e0";

inline constexpr char kToolBg[] = "#f7f8fa";
inline constexpr char kToolHoverBg[] = "#edf2f7";
inline constexpr char kToolPressedBg[] = "#dce7f1";
inline constexpr char kToolBorder[] = "#d8dee5";
inline constexpr char kToolText[] = "#46515c";
inline constexpr char kToolCheckedBg[] = "#e7f0f8";
inline constexpr char kToolCheckedText[] = "#243b53";
inline constexpr char kToolAccentBorder[] = "#52799c";
inline constexpr char kToolDisabledBg[] = "#f3f4f5";
inline constexpr char kToolDisabledText[] = "#a6aeb6";
inline constexpr char kToolDisabledBorder[] = "#e6eaee";

inline constexpr char kMenuMainBg[] = "#fafbfd";
inline constexpr char kMenuMainBorder[] = "#d5dde5";
inline constexpr char kMenuMainHoverBg[] = "#eef4f9";
inline constexpr char kMenuMainHoverBorder[] = "#9bb5cb";
inline constexpr char kMenuMainPressedBg[] = "#e0ebf4";
inline constexpr char kMenuMainCheckedBg[] = "#e0edf7";
inline constexpr char kMenuMainFocusBorder[] = "#6b92b5";
inline constexpr char kMenuMainDisabledBg[] = "#f4f6f8";
inline constexpr char kMenuMainDisabledBorder[] = "#e2e7ec";
inline constexpr char kMenuMainDisabledText[] = "#929eaa";
inline constexpr char kMenuCheckedText[] = "#245d87";

inline constexpr char kMenuAddBg[] = "#4caf50";
inline constexpr char kMenuAddHoverBg[] = "#43a047";
inline constexpr char kMenuAddDisabledBg[] = "#c8e6c9";
inline constexpr char kMenuAddDisabledText[] = "#a5d6a7";

inline constexpr char kMenuRemoveBg[] = "#f44336";
inline constexpr char kMenuRemoveHoverBg[] = "#e53935";
inline constexpr char kMenuRemoveDisabledBg[] = "#ffcdd2";
inline constexpr char kMenuRemoveDisabledText[] = "#ef9a9a";

inline constexpr char kInfoBannerBg[] = "#e7f0f8";
inline constexpr char kInfoBannerText[] = "#243b53";
inline constexpr char kSuccessBannerBg[] = "#e8f5e9";
inline constexpr char kSuccessBannerBorder[] = "#8fc793";
inline constexpr char kSuccessBannerText[] = "#1b5e20";
inline constexpr char kWarningBannerBg[] = "#fff8e1";
inline constexpr char kWarningBannerBorder[] = "#ffcc80";
inline constexpr char kWarningBannerText[] = "#8a4b00";
inline constexpr char kErrorBannerBg[] = "#ffebee";
inline constexpr char kErrorBannerBorder[] = "#ef9a9a";
inline constexpr char kErrorBannerText[] = "#b71c1c";
inline constexpr char kMutedText[] = "#596773";
inline constexpr char kErrorText[] = "#b71c1c";
inline constexpr char kWarningText[] = "#cc6600";
inline constexpr char kSuccessText[] = "#1b7a3d";
inline constexpr char kAccentText[] = "#0066cc";

// 画面を開いてから変わった値（エンジン設定の変更の印・未保存の変更の帯）
inline constexpr char kChangedBg[] = "#eaf2fd";
inline constexpr char kChangedBorder[] = "#1976d2";
inline constexpr char kChangedSoftBorder[] = "#a9c4ec";
inline constexpr char kChangedText[] = "#1d4f99";
inline constexpr char kChangedHoverBg[] = "#f3f8fe";
inline constexpr char kCautionPillBg[] = "#f5c451";
inline constexpr char kCautionPillText[] = "#5c3b00";
inline constexpr char kDangerPillBg[] = "#b3261e";
inline constexpr char kDangerPillText[] = "#ffffff";
inline constexpr char kSubtleBoxBg[] = "#f6f8fa";
inline constexpr char kSubtleBoxBorder[] = "#e1e4e8";
inline constexpr char kRowSeparator[] = "#e6e9ed";
} // namespace Colors

/// ウィジェットの意味論的スタイル役割
enum class Role {
    None,              ///< 役割を外す（既定の見た目に戻す）
    PrimaryAction,     ///< 主操作ボタン（開始・適用・登録・選択など）
    SecondaryAction,   ///< ダイアログ補助操作ボタン（閉じる・キャンセル・設定など）
    DangerAction,      ///< 中止・キャンセル・退出・初期化など注意を要するボタン
    PanelTool,         ///< ドック・パネルの補助ツールボタン（A-/A+・編集アイコンなど）
    PanelToolBar,      ///< 補助ツールボタンを収めるツールバーコンテナ
    PanelToolPadded,   ///< テキスト付き補助ツールボタン（padding: 3px 8px）
    PanelToolCompact,  ///< コンパクトテキスト付き補助ツールボタン（padding: 4px 6px）
    PanelToolMenu,     ///< メニュー矢印を抑止するテキスト付き補助ツールボタン
    CollapsibleToggle, ///< 折りたたみグループのヘッダートグルボタン
    OptionToggle,      ///< エンジン設定のオン/オフ切替ボタン（:checked 対応）
    MenuMain,          ///< メニューウィンドウのメインボタン
    MenuAdd,           ///< メニューウィンドウの + 追加ボタン
    MenuRemove,        ///< メニューウィンドウの × 削除ボタン
    InfoBanner,        ///< ダイアログ内の案内バナー（淡い青背景）
    SuccessBanner,     ///< ダイアログ内の成功・正解バナー（淡い緑背景。QFrame に付ける）
    WarningBanner,     ///< ダイアログ内の注意バナー（淡い橙背景。QLabel のほか、文と操作を並べる QFrame にも付ける）
    ErrorBanner,       ///< ダイアログ内の警告・エラーバナー（淡い赤背景）
    MutedText,         ///< 補助・説明テキスト（グレー）
    BoldText,          ///< 太字テキスト
    AccentText,        ///< 強調青テキスト
    AccentBoldText,    ///< 強調青太字テキスト
    WarningText,       ///< 注意テキスト（オレンジ）
    WarningBoldText,   ///< 注意太字テキスト（未保存など）
    SuccessBoldText,   ///< 正常・読込済太字テキスト（緑太字）
    ErrorText,         ///< エラーテキスト（赤）
    ErrorBoldText,     ///< エラー太字テキスト（赤太字）
    MenuText,          ///< メニューボタンのキャプション（disabled 色付き）
    MenuChecked,       ///< メニューボタンのチェックマーク
    SegmentButton,     ///< 並べて1つを選ぶボタン（:checked を選択中として青く出す）
    SubtleBox,         ///< 淡い灰色の囲み（PC スペックの欄など）
    PlainBox,          ///< 白地に細い枠の囲み（変わる値の表など）
    OptionRow,         ///< エンジン設定のオプション1行（左に透明の帯の幅を取る）
    OptionRowChanged,  ///< 画面を開いてから値が変わったオプションの行（青い帯と淡い青の背景）
    ChangeBadge,       ///< 変わった理由の札（青地に白文字）
    ChangeBadgeOutline,///< 変わった理由の札（白地に青い枠）
    CautionPill,       ///< 注意の件数の札（黄）
    DangerPill,        ///< 危険の件数の札（赤）
    ChangeChip,        ///< 変わった項目へ移る丸いボタン
    ChangesBar,        ///< 未保存の変更の帯（淡い青）
    ChoiceChip,        ///< 押すと値をまとめて入れる丸いボタン（対局の「よく使う設定」）
    LinkAction,        ///< 目立たせない補助操作のボタン（枠のない青い文字。「初期設定に戻す」など）
    HumanPill,         ///< 対局者が人間であることを示す札（淡い青）
    EnginePill,        ///< 対局者がエンジンであることを示す札（淡い橙）
};

/// アプリ全体へ共通スタイルシートを適用する（main.cpp から 1 回呼び出す）
void apply(QApplication* app);

/// QApplication が存在し未適用の場合に一度だけ共通スタイルシートを適用する（単体テスト向け）
void ensureApplied();

/// アプリ全体の共通スタイルシート文字列を返す
const QString& styleSheet();

/// Role に対応する sbqRole プロパティ文字列を返す（None は空文字）
QLatin1StringView roleName(Role role);

/// ウィジェットに意味論的役割を設定する（同じ役割なら何もしない）
void setRole(QWidget* widget, Role role);

/// ウィジェットに設定されている意味論的役割を返す
Role roleOf(const QWidget* widget);

/// ウィジェットに明示的な役割が設定されているか（None 以外）
bool hasRole(const QWidget* widget);

} // namespace AppTheme

#endif // APPTHEME_H
