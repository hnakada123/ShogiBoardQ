#ifndef DIALOGFOOTERLAYOUT_H
#define DIALOGFOOTERLAYOUT_H

/// @file dialogfooterlayout.h
/// @brief ダイアログ下段の操作列（補助部品＋決定ボタン列）の二段折り返しフッターレイアウト

class QDialog;
class QLayout;
class QWidget;

namespace DialogUtils {

/// フッター操作列の挿入結果（二段折り返しフッターを作成した場合のみ footer が非 null）
struct DialogFooterAttachment {
    bool attached = false;
    QLayout* footer = nullptr;
};

/// ダイアログ下段の決定ボタン列の左に補助部品（A-/A+ など）を並べる（狭ければ二段に折り返す）。
DialogFooterAttachment attachDialogFooter(QDialog* dialog, QWidget* leftWidget, bool preferSingleRow = false);

} // namespace DialogUtils

#endif // DIALOGFOOTERLAYOUT_H
