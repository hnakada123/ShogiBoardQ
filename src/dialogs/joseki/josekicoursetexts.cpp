/// @file josekicoursetexts.cpp
/// @brief 定跡学習のコースの語の実装

#include "josekicoursetexts.h"

QString JosekiCourseTexts::category(JosekiCourseCategory category)
{
    switch (category) {
    case JosekiCourseCategory::Castle:    return tr("基本の囲い");
    case JosekiCourseCategory::Ibisha:    return tr("居飛車");
    case JosekiCourseCategory::Furibisha: return tr("振り飛車");
    case JosekiCourseCategory::Other:     break;
    }
    return tr("その他");
}

QString JosekiCourseTexts::custom()
{
    return tr("カスタム");
}

QString JosekiCourseTexts::difficulty(int difficulty)
{
    switch (difficulty) {
    case 1:  return tr("★ 入門");
    case 2:  return tr("★★ 初級");
    default: return tr("★★★ 中級");
    }
}

QString JosekiCourseTexts::due(int count)
{
    // 狭い一覧で、語と数の間で折り返さないようにする
    return tr("復習 %1").arg(count).replace(QLatin1Char(' '), QChar(QChar::Nbsp));
}

QString JosekiCourseTexts::lessonStatus(const JosekiCourseLibrary::LessonState& lesson)
{
    using Status = JosekiCourseLibrary::LessonStatus;
    switch (lesson.status) {
    case Status::NotStarted: break;
    case Status::InProgress: return tr("学習中");
    case Status::Cleared:    return tr("完了（最高 %1%）").arg(lesson.bestAccuracy);
    case Status::Mastered:   return tr("習得済み（最高 %1%）").arg(lesson.bestAccuracy);
    }
    return tr("未挑戦");
}
