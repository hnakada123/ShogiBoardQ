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

#include "dialogcontentfit.h"
#include "dialogfooterlayout.h"
#include "setting.h"

class QComboBox;
class QDialog;
class QLabel;
class QMimeData;

namespace DialogUtils {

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

/// ウィンドウを手前に出す（閉じた・最小化した・ほかのウィンドウの後ろに回したときも）。
void bringToFront(QWidget* window);

/// ウィジェットと全子ウィジェットにフォントを適用する。
void applyFontToAllChildren(QWidget* widget, const QFont& font, const QList<QWidget*>& excluded = {});

/// 余白、ボタンの最小高さ、主操作・補助操作の表現を統一する。
void standardizeDialog(QWidget* dialog);

/// 折り返す文のラベル（PlainText で読む。外から来た文字列を HTML として読ませない）
QLabel* wrappedLabel(const QString& text, QWidget* parent);
/// 見出しのラベル（PlainText・太字。折り返さない）
QLabel* headingLabel(const QString& text, QWidget* parent);
/// 折り返すラベルの文を替える。同じ文なら何もしない
void setWrappedText(QLabel* label, const QString& text);

/// 長い項目名でもレイアウト最小幅を広げすぎないコンパクトなコンボボックス設定を適用する。
void configureCompactCombo(QComboBox* combo, int minContentsLength = 8);

/// ドロップされたもののうち、手元のファイル・フォルダのパス一覧を返す
QStringList localPaths(const QMimeData* mimeData);

} // namespace DialogUtils

#endif // DIALOGLAYOUT_H
