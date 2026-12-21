#ifndef JOSEKICOURSECATALOG_H
#define JOSEKICOURSECATALOG_H

/// @file josekicoursecatalog.h
/// @brief 同梱およびユーザー追加の定跡コースパックを探索・読み込みするカタログ

#include <QList>
#include <QString>
#include <QStringList>

#include "josekicoursetypes.h"

/**
 * @brief 同梱フォルダ（courses/）とユーザーフォルダ（AppPaths::dataDirectory()/courses/）の
 *        定跡コースを安全に探索・検証して保持するカタログ
 */
class JosekiCourseCatalog
{
public:
    JosekiCourseCatalog() = default;

    /// 同梱・ユーザーの両層を再読み込みする
    void reload();

    /// 読み込み済みの有効なコース一覧（同梱 → ユーザーの順、カテゴリ・難易度・ID 順）
    const QList<JosekiCourse>& courses() const { return m_courses; }

    /// storageId でコースを検索する（見つからなければ nullptr）
    const JosekiCourse* findByStorageId(const QString& storageId) const;

    /// 読み込み時にスキップされた不正パックの警告一覧
    const QStringList& warnings() const { return m_warnings; }

    /// 同梱コースフォルダが見つかったか
    bool hasBundledDirectory() const { return !m_resolvedBundledDir.isEmpty(); }
    QString resolvedBundledDirectory() const { return m_resolvedBundledDir; }

    /// 同梱コースの探索先ディレクトリを解決する
    static QString resolveBundledCoursesDirectory();
    /// ユーザー追加コースのルートディレクトリを返す
    static QString customCoursesDirectory();

    /// 単体テスト向けオーバーライド（空文字列で解除）
    static void setBundledCoursesDirectoryOverride(const QString& dirPath);
    static void setCustomCoursesDirectoryOverride(const QString& dirPath);

private:
    void scanLayer(const QString& rootDir, JosekiCourseSourceKind kind, bool requireAllFourLanguages);

    QList<JosekiCourse> m_courses;
    QStringList m_warnings;
    QString m_resolvedBundledDir;
};

#endif // JOSEKICOURSECATALOG_H
