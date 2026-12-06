#ifndef ENGINEENTRY_H
#define ENGINEENTRY_H

/// @file engineentry.h
/// @brief 登録エンジン1件のメタデータ値型

#include <QString>

/// 登録エンジン1つ（名前はエンジンの id name で、登録時に重複しない）
struct EngineEntry {
    QString name;
    QString path;
    QString author;
};

#endif // ENGINEENTRY_H
