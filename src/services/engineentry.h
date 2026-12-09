#ifndef ENGINEENTRY_H
#define ENGINEENTRY_H

/// @file engineentry.h
/// @brief 登録エンジン1件のメタデータ値型

#include <QString>

/// 登録エンジン・内蔵エンジン1つ（名前は登録時に重複しない識別名）
struct EngineEntry {
    QString name;
    QString path;
    QString author;
    bool builtin = false; ///< アプリ内蔵のエンジンなら true（設定の登録一覧には書き出さない）
};

#endif // ENGINEENTRY_H
