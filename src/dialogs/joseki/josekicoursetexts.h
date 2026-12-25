#ifndef JOSEKICOURSETEXTS_H
#define JOSEKICOURSETEXTS_H

/// @file josekicoursetexts.h
/// @brief 定跡学習のコースの分類・難易度・学習の状況を画面に出す語

#include "josekicourselibrary.h"

#include <QCoreApplication>
#include <QString>

/// コースの一覧・絞り込み・詳細で共通の語
class JosekiCourseTexts
{
    Q_DECLARE_TR_FUNCTIONS(JosekiCourseTexts)

public:
    static QString category(JosekiCourseCategory category);
    /// 利用者が足したコース
    static QString custom();
    static QString difficulty(int difficulty);
    /// 復習の期限が来た局面の数
    static QString due(int count);
    static QString lessonStatus(const JosekiCourseLibrary::LessonState& lesson);
};

#endif // JOSEKICOURSETEXTS_H
