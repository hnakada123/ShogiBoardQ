#ifndef DIALOGUTILS_H
#define DIALOGUTILS_H

/// @file dialogutils.h
/// @brief ダイアログ確認・通知ボックスおよび下位レイアウト補助（dialoglayout.h を再公開）

#include <QMessageBox>
#include <QString>

#include "dialoglayout.h"

namespace DialogUtils {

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

} // namespace DialogUtils

#endif // DIALOGUTILS_H
