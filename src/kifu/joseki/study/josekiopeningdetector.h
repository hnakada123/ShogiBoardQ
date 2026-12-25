#ifndef JOSEKIOPENINGDETECTOR_H
#define JOSEKIOPENINGDETECTOR_H

/// @file josekiopeningdetector.h
/// @brief 定跡コースの局面キー索引を使って、現在の棋譜手順から戦型・囲いを自動判定する

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <array>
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
        bool mirrored = false;                          ///< 盤を先後反転して一致したか（コースの学習者と逆の側が組んだ）
        Turn side = Turn::Black;                        ///< 戦法・囲いを組んだ側
    };

    /// 一方の側が組んだ戦法と囲い
    struct SideResult {
        std::optional<Match> opening;                   ///< 戦法（居飛車／振り飛車／その他）の一致
        std::optional<Match> castle;                    ///< 囲い（基本の囲い）の一致

        bool isEmpty() const { return !opening.has_value() && !castle.has_value(); }
    };

    struct Result {
        SideResult black;                               ///< 先手が組んだ戦法・囲い
        SideResult white;                               ///< 後手が組んだ戦法・囲い

        bool isEmpty() const { return black.isEmpty() && white.isEmpty(); }
        const SideResult& side(Turn turn) const { return turn == Turn::Black ? black : white; }
        SideResult& side(Turn turn) { return turn == Turn::Black ? black : white; }
    };

    JosekiOpeningDetector() = default;

    /// カタログから局面キー索引を再構築する（JosekiCourse::openingDetection が false のコースは載せない）
    void buildFromCatalog(const JosekiCourseCatalog& catalog);
    /// コース一覧から直接索引を構築する（単体テスト向け）
    void buildFromCourses(const QList<JosekiCourse>& courses);

    /// 索引に登録されたコース数・判定に使える局面キー数
    int indexedCourseCount() const { return static_cast<int>(m_courses.size()); }
    int indexedPositionCount() const;

    /**
     * @brief 開始局面から現在局面までの SFEN 列（0 手目..現在手目）から戦法・囲いを判定する
     *
     * 先手・後手のそれぞれが組んだ戦法・囲いを別に求める。コースの学習者と逆の側が組んだものは、盤を先後反転して
     * 照らし合わせる。平手では後手は先手より1手遅れるので、反転した局面とコースの局面が一致するのは両者が同じ数だけ
     * 指した局面で、反転では手番を比べない（相手の手と組んだ側の手の1組ずつで進める）。
     *
     * 手順がコースの局面から、コースにない局面へ進んだ（コースを外れた）ときは、それまでの一致を使わない。
     * ただし戦法・囲いが決まった後（ゴールに着いた・飛車を振った・囲いの玉を動かした）に外れたときは使う。
     * 囲いは自分の駒の形なので、相手の手で外れたときと、自分の駒の並びがコースのどこかの局面と同じときも使う。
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
        QSet<QString> shapes;         ///< コースの局面の、先手・後手それぞれの駒の並び（一方の手でコースを外れたかを見る）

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
        bool transposed = false;      ///< 手順前後の途中だけに現れる局面か
        Turn learner = Turn::Black;   ///< コースの学習者の側
    };

    /// 組んだ側・種類（戦法・囲い）ごとの、これまでで最もよい一致の点数
    struct BestScores {
        std::array<std::array<int, 2>, 2> value{{{-1, -1}, {-1, -1}}};  ///< [手番][戦法 0・囲い 1]
    };

    void indexCourse(int courseIndex, const JosekiCourse& course);
    /// 判定に使える局面か（学習者がコースの手を指した後で、浅すぎない局面かゴール。手順前後の局面は戦法・囲いが決まった後だけ）
    static bool isMatchable(const IndexEntry& entry);
    bool courseContains(int courseIndex, const QString& posKey) const;
    bool courseContainsAny(int courseIndex, const QStringList& posKeys) const;
    /// 局面の一方の駒の並びが、コースのどこかの局面のその側の駒の並びと同じか
    bool shapeInCourse(int courseIndex, const QStringList& posKeys, Turn side) const;
    /**
     * @brief 手順がコースを外れた手数をコースごとに求める（その手数までの一致は無効。外れていなければ載らない）
     * @param keys 手数ごとに引く局面キー（反転では手番違いの 2 つ）
     * @param pairwise 反転の照らし合わせか（相手の手と組んだ側の手の 1 組ずつ、2 手後の局面と比べる。
     *                 相手の駒の並びがコースのどの局面にもなければ、相手の手で外れたとみなす）
     */
    QHash<int, int> leftCoursePlies(const QList<QStringList>& keys, bool pairwise) const;
    void considerKeys(const QStringList& posKeys, int recordPly, bool mirrored, const QHash<int, int>& leftPlies,
                      const QString& localeCode, Result& result, BestScores& scores) const;

    QList<CourseInfo> m_courses;
    QHash<QString, QList<IndexEntry>> m_index;  ///< 正規化局面キー → その局面を含むコース
};

#endif // JOSEKIOPENINGDETECTOR_H
