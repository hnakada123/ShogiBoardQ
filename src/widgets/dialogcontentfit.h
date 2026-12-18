#ifndef DIALOGCONTENTFIT_H
#define DIALOGCONTENTFIT_H

/// @file dialogcontentfit.h
/// @brief ダイアログ内の折り返しラベル再計測・レイアウト再活性化・コンテンツ適合リサイズユーティリティ

#include <QSize>

class QDialog;
class QLayout;
class QScrollArea;
class QWidget;

namespace DialogUtils {

/// ウィンドウ最小サイズの下限（ダイアログの明示値とレイアウト最小値の大きい方を保つ）
struct DialogSizeGuard {
    QSize minimumFloor;
    QSize appliedMinimum;
};

/// 折り返しラベルの必要な高さを確保し、内容の重なりを防ぐ。
void fitWrappedLabels(QWidget* dialog);

/// 決定ボタンの列（QDialogButtonBox）のボタンを、文が収まる幅より狭くしない。
void fitButtonBoxes(QWidget* dialog);

/// 折り返しラベル・最小サイズ下限・フッター折り返し高さを考慮し、1 回のリサイズで中身を収める。
void fitDialogToContent(QDialog* dialog, QLayout* footer, DialogSizeGuard& guard, bool fitLabels = true);

/// スクロールの領域の最小の幅を、中身の最小の幅（と縦のスクロールバー・枠）に合わせ続ける。
void fitScrollAreaWidth(QScrollArea* area);

/// root 配下（同一ウィンドウ内）のレイアウトを子→親で無効化し、親→子で同期確定させる。
void refreshLayouts(QWidget* root);

} // namespace DialogUtils

#endif // DIALOGCONTENTFIT_H
