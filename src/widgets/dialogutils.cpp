/// @file dialogutils.cpp
/// @brief 確認・通知メッセージボックス（上位ユーティリティ。下位のレイアウト等は dialoglayout.cpp）

#include "dialogutils.h"
#include "appnotice.h"
#include "appsettings.h"
#include "dialogfontscale.h"

#include <QAbstractButton>

namespace DialogUtils {

namespace {
/// 確認の問いの箱の形（操作名のボタンとキャンセル。既定と Esc はキャンセル）
void setUpConfirmBox(QMessageBox& box, const QString& actionText)
{
    box.setOption(QMessageBox::Option::DontUseNativeDialog);
    box.setTextFormat(Qt::PlainText);   // 文には棋譜や定跡の文字列が入るので HTML として読まない
    box.button(QMessageBox::Yes)->setText(actionText);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    DialogFontScale::install(&box, AppSettings::messageBoxFontSize);
}
} // namespace

bool confirmAction(QWidget* parent, const QString& title, const QString& text,
                   const QString& actionText, QMessageBox::Icon icon)
{
    QMessageBox box(icon, title, text, QMessageBox::Yes | QMessageBox::Cancel, parent);
    setUpConfirmBox(box, actionText);
    return box.exec() == QMessageBox::Yes;
}

QMessageBox* createConfirmBox(QWidget* parent, const QString& title, const QString& text,
                              const QString& actionText, QMessageBox::Icon icon)
{
    auto* box = new QMessageBox(icon, title, text, QMessageBox::Yes | QMessageBox::Cancel, parent);
    setUpConfirmBox(*box, actionText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    return box;
}

void warning(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Warning, title, text);
}

void critical(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Critical, title, text);
}

void information(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Information, title, text);
}

QMessageBox* createNoticeBox(QWidget* parent, QMessageBox::Icon icon, const QString& title, const QString& text)
{
    return AppNotice::createModeless(parent, icon, title, text);
}

} // namespace DialogUtils
