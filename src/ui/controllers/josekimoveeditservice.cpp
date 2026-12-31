/// @file josekimoveeditservice.cpp
/// @brief 定跡手追加・編集・削除ダイアログ操作サービスの実装

#include "josekimoveeditservice.h"

#include "dialogutils.h"
#include "josekibooksession.h"
#include "josekimovedialog.h"
#include "josekitablemodel.h"
#include "notificationpresenter.h"

#include <QCoreApplication>

namespace {

QString trEdit(const char *source)
{
    return QCoreApplication::translate("JosekiMoveEditService", source);
}

} // namespace

namespace JosekiMoveEditService {

bool addMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, bool warnIfEmptySfen)
{
    const QString sfen = targetSfen;
    if (!session || !session->canEdit()) return false;
    if (sfen.isEmpty()) {
        if (warnIfEmptySfen) {
            NotificationPresenter::warning(
                parent, trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "定跡手追加")),
                trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService",
                                         "局面が設定されていません。\n将棋盤で局面を表示してから定跡手を追加してください。")));
        }
        return false;
    }

    JosekiMoveDialog dialog(parent, false);
    dialog.setCurrentSfen(sfen);
    if (dialog.exec() != QDialog::Accepted || !session->canEdit()) return false;

    const JosekiMove newMove = dialog.entry();
    if (session->hasMove(sfen, newMove.move)
        && !DialogUtils::confirmAction(
            parent, trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "確認")),
            trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "指し手「%1」は既に登録されています。\n上書きしますか？"))
                .arg(JosekiTableModel::moveText(newMove.move, sfen)),
            trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "上書きする")))) {
        return false;
    }
    session->addMove(sfen, newMove);
    return true;
}

bool editMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, const JosekiMove &target)
{
    const QString sfen = targetSfen;
    const JosekiMove current = target;
    if (!session || !session->canEdit() || sfen.isEmpty()) return false;
    JosekiMoveDialog dialog(parent, true);
    dialog.setCurrentSfen(sfen);
    dialog.setEntry(current);
    dialog.setEditMoveDisplay(JosekiTableModel::moveText(current.move, sfen));
    if (dialog.exec() != QDialog::Accepted || !session->canEdit()) return false;
    return session->updateMove(sfen, dialog.entry());
}

bool deleteMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, const QString &targetUsiMove)
{
    const QString sfen = targetSfen;
    const QString usiMove = targetUsiMove;
    if (!session || !session->canEdit() || sfen.isEmpty()) return false;
    if (!DialogUtils::confirmAction(
            parent, trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "削除確認")),
            trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "定跡手「%1」を削除しますか？"))
                .arg(JosekiTableModel::moveText(usiMove, sfen)),
            trEdit(QT_TRANSLATE_NOOP("JosekiMoveEditService", "削除する")))
        || !session->canEdit()) {
        return false;
    }
    return session->removeMove(sfen, usiMove);
}

} // namespace JosekiMoveEditService
