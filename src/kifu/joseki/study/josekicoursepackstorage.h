#ifndef JOSEKICOURSEPACKSTORAGE_H
#define JOSEKICOURSEPACKSTORAGE_H

/// @file josekicoursepackstorage.h
/// @brief ユーザー追加の定跡コースパック（course.json + i18n/*.json）の安全な取り込み・書き出し・削除

#include <QString>
#include <QStringList>

#include "josekicoursetypes.h"

namespace JosekiCoursePackStorage {

/// storageId がユーザー追加コース（"custom:<pack_id>"）か
bool isCustomStorageId(const QString& storageId);
/// "custom:<pack_id>" から <pack_id> を取り出す（不正・非カスタム時は空）
QString extractCustomPackId(const QString& storageId);

/// ユーザー追加コースフォルダを安全に準備（未作成なら作成）し、正規化パスを返す
QString ensureCustomCoursesDirectory(QString* errorOut = nullptr);

/// 外部コースフォルダを検証し、ユーザー追加コースフォルダへ原子的に取り込む。
/// 成功時は取り込み後の storageId（"custom:<pack_id>"）を返す。失敗時は空文字。
QString importFromDirectory(const QString& sourceDir, QString* errorOut = nullptr,
                            QStringList* issueMessagesOut = nullptr);

/// 指定コース（同梱・カスタムいずれも可）を destParentDir/<pack_id> へ書き出す。
/// 既存フォルダの上書きは行わず、重複時は安全な連番を割り当てる。
bool exportCourse(const JosekiCourse& course, const QString& destParentDir,
                  QString* exportedDirOut = nullptr, QString* errorOut = nullptr);

/// ユーザー追加コース（"custom:<pack_id>"）を安全に削除する。同梱コースは拒否する。
bool removeCustomCourse(const QString& storageId, QString* errorOut = nullptr);

} // namespace JosekiCoursePackStorage

#endif // JOSEKICOURSEPACKSTORAGE_H
