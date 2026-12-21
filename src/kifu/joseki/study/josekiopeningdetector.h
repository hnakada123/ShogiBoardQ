#ifndef JOSEKIOPENINGDETECTOR_H
#define JOSEKIOPENINGDETECTOR_H

/// @file josekiopeningdetector.h
/// @brief 定跡コースの局面キー索引を使って、現在の棋譜手順から戦型・囲いを自動判定する

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

#include "josekicoursetypes.h"

class JosekiCourseCatalog;

/**
 * @brief 同梱・カスタム定跡コースの局面キー索引を構築し、棋譜の現在手数までの手順から
 *        戦法（居飛車・振り飛車・その他）と囲い（基本の囲い）を自動判定するクラス
 */
class JosekiOpeningDetector
{
public:
    struct Match {
        QString storageId;                              ///< 一致したコースの storageId
        QString title;                                  ///< 指定言語でのコース名
        JosekiCourseCategory category = JosekiCourseCategory::Other;
        int matchedPly = 0;                             ///< 棋譜中で一致した手数
        bool isGoal = false;                            ///< コースのゴール局面に到達したか
        bool mirrored = false;                          ///< 先後反転（後手側視点）で一致したか
    };

    struct Result {
        std::optional<Match> opening;                   ///< 戦法（居飛車／振り飛車／その他）の一致
        std::optional<Match> castle;                    ///< 囲い（基本の囲い）の一致

        bool isEmpty() const { return !opening.has_value() && !castle.has_value(); }
    };

    JosekiOpeningDetector() = default;

    /// カタログから局面キー索引を再構築する
    void buildFromCatalog(const JosekiCourseCatalog& catalog);
    /// コース一覧から直接索引を構築する（単体テスト向け）
    void buildFromCourses(const QList<JosekiCourse>& courses);

    /// 索引に登録されたコース数・局面キー数
    int indexedCourseCount() const { return static_cast<int>(m_courses.size()); }
    int indexedPositionCount() const { return static_cast<int>(m_index.size()); }

    /// 開始局面から現在局面までの SFEN 列（0 手目..現在手目）から戦法・囲いを判定する
    Result detect(const QStringList& sfensUpToCurrent, const QString& localeCode = {}) const;

    /// 1 局面 SFEN を先後反転（180° 回転・駒色/手番/持駒反転）した正規化局面キーを返す
    static QString flipNormalizedPositionKey(const QString& sfenOrKey);

private:
    struct CourseInfo {
        QString storageId;
        QString titleKey;
        JosekiCourseCategory category = JosekiCourseCategory::Other;
        QHash<QString, QHash<QString, QString>> translations;

        QString translate(const QString& key, const QString& localeCode) const;
    };

    struct IndexEntry {
        int courseIndex = -1;
        int coursePly = 0;    ///< コース手順における概算手数（深いほど具体的）
        bool isGoal = false;  ///< ゴール局面か
    };

    void indexCourse(int courseIndex, const JosekiCourse& course);
    void considerKey(const QString& posKey, int recordPly, bool mirrored,
                     const QString& localeCode, Result& result,
                     int& bestOpeningScore, int& bestCastleScore) const;

    QList<CourseInfo> m_courses;
    QHash<QString, QList<IndexEntry>> m_index;
};

#endif // JOSEKIOPENINGDETECTOR_H
