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

    /// 索引に登録されたコース数・判定に使える局面キー数
    int indexedCourseCount() const { return static_cast<int>(m_courses.size()); }
    int indexedPositionCount() const;

    /**
     * @brief 開始局面から現在局面までの SFEN 列（0 手目..現在手目）から戦法・囲いを判定する
     *
     * 手順がコースの局面から、コースにない局面へ進んだ（コースを外れた）ときは、それまでの一致を使わない。
     * ただし戦法・囲いが決まった後（ゴールに着いた・飛車を振った・囲いの玉を動かした）に外れたときは使う。
     * 囲いは自分の駒の形なので、相手の手で外れたときも使う。
     */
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

    /// コースに含まれる 1 局面（コースの手順・分岐でたどれる局面をすべて持つ）
    struct IndexEntry {
        int courseIndex = -1;
        int coursePly = 0;            ///< コース手順での手数（開始局面からたどった手数。深いほど具体的）
        bool isGoal = false;          ///< ゴール局面か
        bool committed = false;       ///< 学習者がコースの手を 1 手以上指した後の局面か（判定に使うのはこの局面だけ）
        bool learnerToMove = false;   ///< 学習者の手番か
        bool hasContinuation = false; ///< コースにこの局面からの手があるか
        bool established = false;     ///< 戦法・囲いが決まった局面か（ゴール、飛車を振った後、囲いの玉を動かした後）
    };

    void indexCourse(int courseIndex, const JosekiCourse& course);
    /// 判定に使える局面か（学習者がコースの手を指した後で、浅すぎない局面かゴール）
    static bool isMatchable(const IndexEntry& entry);
    bool courseContains(int courseIndex, const QString& posKey) const;
    /// 手順がコースを外れた手数をコースごとに求める（その手数までの一致は無効。外れていなければ載らない）
    QHash<int, int> leftCoursePlies(const QStringList& keys) const;
    void considerKey(const QString& posKey, int recordPly, bool mirrored,
                     const QHash<int, int>& leftPlies, const QString& localeCode, Result& result,
                     int& bestOpeningScore, int& bestCastleScore) const;

    QList<CourseInfo> m_courses;
    QHash<QString, QList<IndexEntry>> m_index;  ///< 正規化局面キー → その局面を含むコース
};

#endif // JOSEKIOPENINGDETECTOR_H
