#ifndef DIALOGUTILS_H
#define DIALOGUTILS_H

#include <QFont>
#include <QList>
#include <QMessageBox>
#include <QSize>
#include <QWidget>
#include <functional>

#include "setting.h"

class QLabel;
class QMimeData;
class QScrollArea;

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
/// Qt は表示のたびに「後でウィンドウ全体を描き直す」知らせを予約する。画面に出た知らせのほうが先に
/// 届くと、1度描いた後でその予約がもう1度全体を描かせる（開くたびに全部の部品を2回描く）。
/// 予約を表示の直後に済ませて、開くときの描画を1回にする。モーダルの exec は、開いた直後に
/// 予約が先に処理されるので、そのままでよい。
void showWindow(QWidget* window);

/// 親のウィンドウと前後を入れ替えられる、独立したウィンドウにする（表示の前に呼ぶ。表示のたびに呼んでよい）。
/// 親のあるトップレベルの部品を、OS は親の子ウィンドウとして扱い、いつも親の前面に置く（親を前面に出せない）。
/// 通常のウィンドウの型にして、OS の親子関係だけを外す。QWidget の親は残すので、所有・スタイル・最初の位置は
/// 変わらない。閉じてもアプリの終了の条件にしない。本体と行き来して使うウィンドウ（浮動のドック・P2P対局）に使う
void makeIndependentWindow(QWidget* window);

/// ウィジェットと全子ウィジェットにフォントを適用する。
/// KDE Breeze テーマでは setFont() が子ウィジェットに伝播しないため、
/// 明示的に全子ウィジェットにフォントを設定する。ダイアログが持つメニューにも適用する。
/// 盤面など自前で文字の大きさを決めるウィジェットは excluded に渡すと、その部分木ごと対象外にする。
void applyFontToAllChildren(QWidget* widget, const QFont& font, const QList<QWidget*>& excluded = {});

/// 余白、ボタンの最小高さ、主操作・補助操作の表現を統一する。
void standardizeDialog(QWidget* dialog);

/// 折り返しラベルの必要な高さを確保し、内容の重なりを防ぐ。各ラベルの最小の高さを今の文と幅に合わせて決め、
/// ダイアログを広げる（最小の高さの計算は、折り返すラベルを1行として数えるため）。入れ子の配置（囲み・スクロールの
/// 領域）まで済ませてから戻るので、呼んだ直後から欠けずに描ける。表示の前は何もしない
void fitWrappedLabels(QWidget* dialog);

/// 決定ボタンの列（QDialogButtonBox）のボタンを、文が収まる幅より狭くしない。共通のスタイルシートの min-width は
/// 部品の明示の最小の幅になり、配置は文の幅よりそれを優先するので、長い文（日本語の「キャンセル(C)」・件数を足した
/// 「適用」）はダイアログを縮めると切れる。sizeHint は min-width を含むので、それより狭くはならない。
/// DialogFontScale が表示と配置のやり直しのたびに呼ぶ
void fitButtonBoxes(QWidget* dialog);

/// スクロールの領域の最小の幅を、中身の最小の幅（と縦のスクロールバー・枠）に合わせ続ける。QScrollArea は中身の
/// 最小の幅をダイアログの最小の幅に数えないので、縮めると横にスクロールして中身の右端が切れる。中身の配置が変わる
/// たびに合わせ直す（隠した部品を出し直したときは中身に知らせが来ないので、中身の大きさの変化を知らされる
/// ビューポートも見る）。中身が画面より広くなる（大きな文字）ときは、画面に収まる幅までにして横にスクロールさせる。
/// 中身（setWidget）を入れてから呼ぶ
void fitScrollAreaWidth(QScrollArea* area);

/// root 配下（同一ウィンドウ内）のレイアウトを子→親で無効化し、親→子で同期確定させる。
/// 入れ子の囲みやタブ内で文・表示を切り替えた直後に最新の高さ・幅を計測したいときに使う
void refreshLayouts(QWidget* root);

/// 折り返す文のラベル（PlainText で読む。外から来た文字列を HTML として読ませない）
QLabel* wrappedLabel(const QString& text, QWidget* parent);
/// 見出しのラベル（PlainText・太字。折り返さない）
QLabel* headingLabel(const QString& text, QWidget* parent);
/// 折り返すラベルの文を替える。fitWrappedLabels が前の文に合わせて固定した最小の高さを外してから入れる
/// （外さないと、短い文に替えても前の高さが残る）。同じ文なら何もしない
void setWrappedText(QLabel* label, const QString& text);

/// 確認を、実行する操作名のボタンと「キャンセル」で尋ねる。操作を選んだときだけ true を返す。
/// KDE（KF6）では Yes/No の訳がなく、日本語の画面でも英語のまま表示されるため使わない。
/// 操作のボタンは QMessageBox::Yes、既定のボタンと Esc はキャンセル。
bool confirmAction(QWidget* parent, const QString& title, const QString& text,
                   const QString& actionText, QMessageBox::Icon icon = QMessageBox::Question);

/// confirmAction と同じ問いの箱を、待たずに出すために作る（閉じたら消える）。出すのは呼ぶ側（show）で、
/// 答えは finished で受ける（操作を選べば QMessageBox::Yes、キャンセル・閉じるは QMessageBox::Cancel）
QMessageBox* createConfirmBox(QWidget* parent, const QString& title, const QString& text,
                              const QString& actionText, QMessageBox::Icon icon = QMessageBox::Question);

/// 知らせのメッセージボックス（dialogs・widgets 用。ui・app は NotificationPresenter を使う）。
/// QMessageBox の静的関数は文を自動判定し、外から来た文字列が HTML として読まれるので、文は PlainText で出す
void warning(QWidget* parent, const QString& title, const QString& text);
void critical(QWidget* parent, const QString& title, const QString& text);
void information(QWidget* parent, const QString& title, const QString& text);

/// 上の知らせと同じ箱を、待たずに出すために作る（PlainText・モードレス・閉じたら消える）。出すのは呼ぶ側（show）。
/// 外から届く知らせ（通信プロセスの通知など）の処理の中で出すときに使い、入れ子のイベントループに入らない
QMessageBox* createNoticeBox(QWidget* parent, QMessageBox::Icon icon, const QString& title, const QString& text);

/// ドロップされたもののうち、手元のファイル・フォルダのパス一覧を返す
QStringList localPaths(const QMimeData* mimeData);

} // namespace DialogUtils

#endif // DIALOGUTILS_H
