#ifndef JOSEKIMOVEEDITSERVICE_H
#define JOSEKIMOVEEDITSERVICE_H

/// @file josekimoveeditservice.h
/// @brief 定跡ウィンドウ・定跡ツリー間で共用する定跡手追加・編集・削除ダイアログ操作サービス

#include "josekitypes.h"

#include <QString>

class JosekiBookSession;
class QWidget;

/**
 * @brief 定跡手の追加・編集・削除ダイアログと確認フローを一元化するサービス
 */
namespace JosekiMoveEditService {

/// 定跡手追加ダイアログを開いてセッションへ登録する（warnIfEmptySfen=true なら局面未設定時に警告）
bool addMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, bool warnIfEmptySfen = false);

/// 定跡手編集ダイアログを開いてセッションを更新する
bool editMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, const JosekiMove &target);

/// 確認ダイアログを出して定跡手を削除する
bool deleteMove(JosekiBookSession *session, QWidget *parent, const QString &targetSfen, const QString &targetUsiMove);

} // namespace JosekiMoveEditService

#endif // JOSEKIMOVEEDITSERVICE_H
