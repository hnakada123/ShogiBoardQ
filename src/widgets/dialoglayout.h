#ifndef DIALOGLAYOUT_H
#define DIALOGLAYOUT_H

/// @file dialoglayout.h
/// @brief ダイアログ・ウィンドウのサイズ復元・フォント適用・レイアウト調整・ラベル生成の下位ユーティリティ

#include <QFont>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>

#include "setting.h"

class QDialog;
class QLabel;
class QLayout;
class QMimeData;
class QScrollArea;

namespace DialogUtils {

/// ウィンドウ最小サイズの下限（ダイアログの明示値とレイアウト最小値の大きい方を保つ）
struct DialogSizeGuard {
    QSize minimumFloor;
    QSize appliedMinimum;
};

/// フッター操作列の挿入結果（二段折り返しフッターを作成した場合のみ footer が非 null）
struct DialogFooterAttachment {
    bool attached = false;
    QLayout* footer = nullptr;
};

/// 保存済みサイズを復元する。savedSize が無効または小さすぎる場合は何もしない。
void restoreDialogSize(QWidget* dialog, const QSize& savedSize);

/// 設定に保存したサイズを復元する（ダイアログの大きさは設定の宣言の表に1行で書く）
inline void restoreDialogSize(QWidget* dialog, const Setting<QSize>& setting)
{
    restoreDialogSize(dialog, setting());
}

/// 大きさの設定を戻し、閉じた（Hide の）ときに保存する。文字の大きさを持たない窓のため。
/// A-/A+ のあるダイアログは DialogFontScale の options.size に渡す
void rememberDialogSize(QDialog* dialog, const Setting<QSize>& setting);

/// 現在のウィジェットサイズを保存する。
void saveDialogSize(const QWidget* dialog, const std::function<void(const QSize&)>& setter);

/// 現在のウィジェットサイズを設定に保存する
inline void saveDialogSize(const QWidget* dialog, const Setting<QSize>& setting)
{
    setting.set(dialog->size());
}

/// モーダルでないウィンドウを表示する（show の代わりに使う）。
void showWindow(QWidget* window);

/// 親のウィンドウと前後を入れ替えられる、独立したウィンドウにする（表示の前に呼ぶ。表示のたびに呼んでよい）。
void makeIndependentWindow(QWidget* window);

/// ウィジェットと全子ウィジェットにフォントを適用する。
void applyFontToAllChildren(QWidget* widget, const QFont& font, const QList<QWidget*>& excluded = {});

/// 余白、ボタンの最小高さ、主操作・補助操作の表現を統一する。
void standardizeDialog(QWidget* dialog);

/// 折り返しラベルの必要な高さを確保し、内容の重なりを防ぐ。
void fitWrappedLabels(QWidget* dialog);

/// 決定ボタンの列（QDialogButtonBox）のボタンを、文が収まる幅より狭くしない。
void fitButtonBoxes(QWidget* dialog);

/// ダイアログ下段の決定ボタン列の左に補助部品（A-/A+ など）を並べる（狭ければ二段に折り返す）。
DialogFooterAttachment attachDialogFooter(QDialog* dialog, QWidget* leftWidget, bool preferSingleRow = false);

/// 折り返しラベル・最小サイズ下限・フッター折り返し高さを考慮し、1 回のリサイズで中身を収める。
void fitDialogToContent(QDialog* dialog, QLayout* footer, DialogSizeGuard& guard, bool fitLabels = true);

/// スクロールの領域の最小の幅を、中身の最小の幅（と縦のスクロールバー・枠）に合わせ続ける。
void fitScrollAreaWidth(QScrollArea* area);

/// root 配下（同一ウィンドウ内）のレイアウトを子→親で無効化し、親→子で同期確定させる。
void refreshLayouts(QWidget* root);

/// 折り返す文のラベル（PlainText で読む。外から来た文字列を HTML として読ませない）
QLabel* wrappedLabel(const QString& text, QWidget* parent);
/// 見出しのラベル（PlainText・太字。折り返さない）
QLabel* headingLabel(const QString& text, QWidget* parent);
/// 折り返すラベルの文を替える。同じ文なら何もしない
void setWrappedText(QLabel* label, const QString& text);

/// ドロップされたもののうち、手元のファイル・フォルダのパス一覧を返す
QStringList localPaths(const QMimeData* mimeData);

} // namespace DialogUtils

#endif // DIALOGLAYOUT_H
