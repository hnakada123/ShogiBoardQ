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
    saveDialogSize(dialog, [&setting](const QSize& size) { setting.set(size); });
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

/// 待っている配置のやり直しの知らせ（LayoutRequest）を先に届ける。知らせは入れ子の部品から1段ずつ親へ伝わるので、
/// 入れ子の段数の分だけ繰り返す（届く前に測ると、変わる前の大きさになる）
void deliverLayoutRequests();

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
