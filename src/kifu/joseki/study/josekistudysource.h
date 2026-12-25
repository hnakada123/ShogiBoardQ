#ifndef JOSEKISTUDYSOURCE_H
#define JOSEKISTUDYSOURCE_H

/// @file josekistudysource.h
/// @brief 定跡学習セッションが参照する抽象教材ソースとコースパック実装

#include <QString>
#include <QStringList>
#include <optional>

#include "josekicoursetypes.h"

/**
 * @brief 学習セッション（解説・ドリル）が局面ノードと文言を照会する抽象ソース
 *
 * Phase 1 では CoursePackStudySource（course.json）を提供し、
 * Phase 2 で JosekiBookStudySource（JosekiBookView ラッパ）を同じインタフェースで追加する。
 */
class JosekiStudySource
{
public:
    virtual ~JosekiStudySource() = default;

    virtual QString courseId() const = 0;
    virtual QString lessonId() const = 0;
    virtual QString courseTitle() const = 0;
    virtual QString lessonTitle() const = 0;
    virtual QString goalText() const = 0;
    virtual Turn learnerSide() const = 0;
    virtual QString startSfen() const = 0;
    /// 開始局面に至った手（USI。盤に直前の手として示す。なければ空）
    virtual QString precedingMoveUsi() const { return {}; }
    virtual QStringList mainLine() const = 0;
    virtual int maxPlies() const = 0;

    /// 手数なし正規化 SFEN キーに対応する局面ノードを返す
    virtual std::optional<JosekiPositionNode> positionNode(const QString& normalizedSfenKey) const = 0;
    /// 目標局面に到達したか
    virtual bool isGoal(const QString& normalizedSfenKey) const = 0;
    /// 翻訳キーを表示文字列へ解決する
    virtual QString translate(const QString& key) const = 0;
};

/// 定跡コースパック（JosekiCourse + JosekiLesson）を扱う教材ソース
class CoursePackStudySource final : public JosekiStudySource
{
public:
    CoursePackStudySource(JosekiCourse course, const QString& lessonId, QString localeCode = {})
        : m_course(std::move(course))
        , m_localeCode(std::move(localeCode))
    {
        if (const JosekiLesson* found = m_course.findLesson(lessonId)) {
            m_lesson = *found;
        } else if (!m_course.lessons.isEmpty()) {
            m_lesson = m_course.lessons.first();
        }
    }

    QString courseId() const override { return m_course.storageId; }
    QString lessonId() const override { return m_lesson.id; }
    QString courseTitle() const override { return m_course.translate(m_course.titleKey, m_localeCode); }
    QString lessonTitle() const override { return m_course.translate(m_lesson.titleKey, m_localeCode); }
    QString goalText() const override { return m_course.translate(m_lesson.goalKey, m_localeCode); }
    Turn learnerSide() const override { return m_lesson.learnerSide; }
    QString startSfen() const override { return m_lesson.startSfen; }
    QStringList mainLine() const override { return m_lesson.mainLine; }
    int maxPlies() const override { return m_lesson.maxPlies; }

    std::optional<JosekiPositionNode> positionNode(const QString& normalizedSfenKey) const override
    {
        const auto it = m_course.positions.constFind(normalizedSfenKey);
        if (it == m_course.positions.constEnd()) return std::nullopt;
        return *it;
    }

    bool isGoal(const QString& normalizedSfenKey) const override
    {
        return m_lesson.goalPositionKeys.contains(normalizedSfenKey);
    }

    QString translate(const QString& key) const override
    {
        return m_course.translate(key, m_localeCode);
    }

private:
    JosekiCourse m_course;
    JosekiLesson m_lesson;
    QString m_localeCode;
};

#endif // JOSEKISTUDYSOURCE_H
