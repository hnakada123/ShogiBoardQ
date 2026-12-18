#ifndef JOSEKIBOOK_H
#define JOSEKIBOOK_H

/// @file josekibook.h
/// @brief 定跡のデータ（局面ごとの定跡手）の値型

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <functional>
#include <optional>

#include "josekitypes.h"
#include "shogiposition.h"
#include "threadtypes.h"

/**
 * @brief 定跡のデータ（値型・Qt 暗黙共有）
 *
 * 局面のキー（手数を除いた SFEN。持ち駒の並びは正規化する）から局面の登録を引く表を1つだけ持つ。
 * 局面は手数を区別せずに引く（局面は手数付きの SFEN のままで渡してよい）。
 *
 * やねうら王の定跡ファイルには、同じ局面が手数違いで別々に登録されていることがある。
 * 99% 以上を占める単一手数登録は PositionRecord の主配列に直接置き、2件目以降の手数違い登録のみ
 * extra に並べる型安全構造とする（ヘッダセンチネル混在配列を使わない）。
 * 定跡手のない登録は持たない（最後の定跡手を消すと登録も消える）。
 */
class JosekiBook
{
public:
    /// 詰めた形の定跡手 1 件（コーデックの読取り・Builder 構築の両方で共有する）
    struct StoredMove {
        quint32 move = 0;      ///< 0=none, 1..0x7FFFFFFF=USI, >=0x80000000=m_tokens
        quint32 next = 0;      ///< 予想応手の番号
        qint32 value = 0;
        qint32 depth = 0;
        qint32 frequency = 0;
        quint32 comment = 0;   ///< m_comments の番号（0 は無し）
    };
    using MoveList = QList<StoredMove>;

    /// 手数ごとの定跡手登録（2件目以降用）
    struct PlyEntry {
        int ply = 1;
        MoveList moves;
    };

    /// 1 局面の登録（単一手数登録は主配列へ直接格納し、手数違い登録のみ extra へ置く）
    struct PositionRecord {
        int ply = 1;
        MoveList moves;
        QList<PlyEntry> extra;
    };

    /// 単一局面の登録状態（手数違い・並び順・コメント実体を含む Undo 復元用スナップショット）
    struct PositionSnapshot {
        QByteArray key;
        struct Group {
            int ply = 1;
            QList<JosekiMove> moves;
        };
        QList<Group> groups; ///< 空なら未登録を表す
    };

    /// コーデックから不変条件を保ったまま高速に JosekiBook を構築する公開ビルダー
    class Builder
    {
    public:
        /// 同一局面キーが重複出現した際の扱い
        enum class DuplicatePolicy {
            Reject,       ///< 既存キーがあれば無視して false を返す（.ybb 向け）
            GroupByPly,   ///< 同一手数なら重複指し手を除いて追記、異手数なら別グループとして追加（.db 向け）
            MergePrimary, ///< 既存局面の主配列へ重複指し手を除いて追記（.sbk 向け）
        };

        explicit Builder(JosekiBook &book);

        void reservePositions(qsizetype count);
        quint32 encodeMoveBytes(QByteArrayView text);
        quint32 storeComment(const QString &comment);
        void appendCommentLine(quint32 &commentIndex, const QString &text);

        /// 指定ポリシーで局面登録を追記する（Reject 時に重複キーがあれば false）
        bool addPosition(QByteArray key, int ply, MoveList moves, DuplicatePolicy policy,
                         QSet<quint32> moveCodes = {});
        /// 重複局面バッファを確定反映する
        void finish();

    private:
        struct Registration {
            int ply = 1;
            MoveList moves;
            QSet<quint32> codes;
        };
        struct RepeatedPosition {
            QList<Registration> registrations;
            QHash<int, qsizetype> byPly;
        };

        void addGroupedMoves(const QByteArray &key, int ply, MoveList moves, QSet<quint32> moveCodes);
        void mergeIntoPrimary(const QByteArray &key, int ply, MoveList moves);

        JosekiBook &m_book;
        QHash<QByteArray, RepeatedPosition> m_repeated;
        QHash<QByteArray, QSet<quint32>> m_primarySeen;
    };

    bool isEmpty() const { return m_positions.isEmpty(); }
    /// 局面の数（同じ局面を手数違いで登録していても1つと数える）
    int positionCount() const { return static_cast<int>(m_positions.size()); }

    /// 局面が登録されているか
    bool contains(const QString &sfen) const;
    /// 局面の登録（手数違いの登録があれば sfen と同じ手数のもの、無ければ最初のもの）の手数付きの SFEN（無ければ空）
    QString registeredSfen(const QString &sfen) const;
    /// 局面を登録した手数（ファイルの順。無ければ空）
    QList<int> registeredPlies(const QString &sfen) const;
    /// 局面の定跡手（無ければ空）
    QList<JosekiMove> movesAt(const QString &sfen) const;
    /// 局面の値の定跡手（手順をたどるときに、局面を文字列にせずに引く）
    QList<JosekiMove> movesAt(const Position &position) const;
    /// 1 回のハッシュ探索で存在・登録 SFEN・登録手数一覧・定跡手一覧をまとめて返す
    JosekiPositionLookup lookupPosition(const QString &sfen) const;
    bool hasMove(const QString &sfen, const QString &usiMove) const;
    /// 局面の定跡手のうち、出現頻度が、同じなら評価値が最も高い手（それも同じならファイルで先の手。局面が無ければ空）。
    QString leadingMove(const QString &sfen) const;

    /// 定跡手を足す。同じ指し手があればその場で置き換える。新しい局面は sfen の手数（無ければ1手目）で登録する
    void putMove(const QString &sfen, const JosekiMove &move);
    /// 予想応手を書き換えるか
    enum class NextMoveUpdate { Replace, Keep };
    /// move.move の定跡手の値・コメント（と、Replace なら予想応手）を書き換える。無ければ false
    bool updateMove(const QString &sfen, const JosekiMove &move, NextMoveUpdate next = NextMoveUpdate::Replace);
    /// 定跡手を消す（最後の手なら局面も消す）。無ければ false
    bool removeMove(const QString &sfen, const QString &usiMove);

    /// 定跡手を並べ替えるときの順
    enum class SortKey { Frequency, Value };
    /// 局面の定跡手 usiMove を index 番目（0 始まり。範囲外は端）へ移す。並びが変わったら true。
    bool moveTo(const QString &sfen, const QString &usiMove, int index);
    /// 局面の定跡手を key の高い順に並べる。並びが変わったら true
    bool sortMoves(const QString &sfen, SortKey key);

    /// sfen の局面の現在登録状態をすべて取得する（未登録なら groups が空）
    PositionSnapshot takePositionSnapshot(const QString &sfen) const;
    /// takePositionSnapshot で取得した状態へ復元する（groups が空なら局面を削除）
    void restorePositionSnapshot(const PositionSnapshot &snapshot);

    /// 棋譜で指された手を数える。新しく足したら true
    bool addPlayedMove(const QString &sfen, const QString &usiMove, int count = 1, const QString &comment = QString());

    /// 別の定跡を足すときの、同じ指し手の扱い
    struct MergeOptions {
        bool preferIncoming = false;  ///< 予想応手・評価値・深さ・コメントを足す側の値にする（コメントは足す側にあるときだけ）
        bool sumFrequency = true;     ///< 出現頻度を足し合わせる（しなければ優先する側の値）
    };
    /// 別の定跡を足した結果
    struct MergeStats {
        int addedPositions = 0;  ///< 足した局面
        int addedMoves = 0;      ///< 足した定跡手（足した局面の手を含む）
        int updatedMoves = 0;    ///< 同じ指し手があった定跡手
    };
    /// other の局面と定跡手を足す。今の定跡に無い局面は手数違いの登録もそのまま写す
    MergeStats mergeFrom(const JosekiBook &other, const MergeOptions &options, const CancelFlag &cancel = {});

    /// この定跡データが使用している情報項目の集合を返す（保存形式の対応機能との差分で欠落判定する）
    JosekiCapabilities usedCapabilities() const;

    // --- コーデック向け読み取り専用シリアライズ API ---
    static QByteArray positionKeyOf(const QString &sfen);
    static QByteArray positionKeyOf(const Position &position);
    static std::optional<int> plyOf(const QString &sfen);

    void appendMoveText(QByteArray &out, quint32 code) const;
    QString commentAt(quint32 commentIndex) const;
    /// 全局面を不定順で走査する（visitor が false を返したら中断）
    void forEachPosition(const std::function<bool(const QByteArray &key, const PositionRecord &record)> &visitor) const;
    /// 全局面を SFEN キー昇順で走査する（visitor が false を返したら中断）
    void forEachPositionSorted(const std::function<bool(const QByteArray &key, const PositionRecord &record)> &visitor) const;

    void clear();

#ifdef SHOGIBOARDQ_TESTING
    qsizetype commentPoolSizeForTesting() const { return m_comments.size(); }
    qsizetype freeCommentCountForTesting() const { return m_freeComments.size(); }
    bool isPositionTableDetachedForTesting() const { return m_positions.isDetached(); }
#endif

private:
    static const MoveList *resolveMoves(const PositionRecord &entries, std::optional<int> ply, int *outPly = nullptr);
    static MoveList *resolveMoves(PositionRecord &entries, std::optional<int> ply, int *outExtraIndex = nullptr);
    static qsizetype indexOf(const MoveList &moves, quint32 moveCode);

    QList<JosekiMove> unpackMoves(const MoveList &moves) const;
    quint32 encodeMove(QStringView text);
    quint32 encodeMoveBytes(QByteArrayView text);
    std::optional<quint32> findMoveCode(QStringView text) const;
    QString decodeMove(quint32 code) const;
    quint32 storeComment(const QString &comment, quint32 index = 0);
    void releaseComment(quint32 index);
    void appendCommentLine(quint32 &index, const QString &text);
    void assign(StoredMove &target, const JosekiMove &move);
    JosekiMove unpack(const StoredMove &packed) const;
    MoveList &findOrCreateMoves(const QByteArray &key, const QString &sfen);
    void mergeGroup(MoveList &targetMoves, const MoveList &incomingMoves, const JosekiBook &other,
                    const MergeOptions &options, MergeStats &stats);

    QHash<QByteArray, PositionRecord> m_positions;
    QStringList m_tokens;                  ///< USI として読めない指し手の文字列（番号は kTokenBase から）
    QHash<QString, quint32> m_tokenCodes;  ///< m_tokens の逆引き
    QStringList m_comments{QString()};     ///< コメント（[0] は空）
    QList<quint32> m_freeComments;         ///< 解放済みコメントスロットのフリーリスト
};

#endif // JOSEKIBOOK_H
