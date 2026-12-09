#ifndef JOSEKIBOOK_H
#define JOSEKIBOOK_H

/// @file josekibook.h
/// @brief 定跡のデータ（局面ごとの定跡手）の値型と、定跡ファイル（.db / .ybb / .sbk / .bin）の読み書き

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <functional>
#include <memory>
#include <optional>
#include <variant>

#include "josekibooksource.h"
#include "josekitypes.h"
#include "shogiposition.h"
#include "threadtypes.h"

class JosekiBook;
class JosekiBookView;
struct JosekiLoadResult;
struct JosekiSaveResult;

/// 定跡形式（.db / .ybb / .sbk / .bin）の読み書き（UI に触れないので、ワーカースレッドから呼べる）
namespace JosekiBookFile {
/// .ybb / ソート済み .db を自動的にオンザフライ読み取り専用へ切り替えるファイルサイズ閾値（64 MB）
inline constexpr qint64 kDefaultOnTheFlyThresholdBytes = 64LL * 1024 * 1024;

/// 定跡ファイルを開く（Apery .bin や閾値超の .ybb / ソート済み .db はオンザフライ読取専用で開く）
[[nodiscard]] JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});
/// 編集・マージ用に全件メモリへ読み込む（Apery .bin は非対応のためエラー）
[[nodiscard]] JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel = {});
[[nodiscard]] JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel = {});

/// やねうら王バイナリ定跡ファイルの拡張子（.ybb。大文字小文字を区別しない）か
bool isYbbSuffix(const QString &filePath);
/// ShogiGUI 定跡ファイルの拡張子（.sbk。大文字小文字を区別しない）か
bool isSbkSuffix(const QString &filePath);
/// Apery 定跡ファイルの拡張子（.bin。大文字小文字を区別しない）か
bool isBinSuffix(const QString &filePath);
/// 定跡ファイルの拡張子（.db / .ybb / .sbk / .bin。大文字小文字を区別しない）のファイルか
bool hasBookSuffix(const QString &filePath);
/// 定跡ファイルの拡張子が無ければ .db を付ける（空なら空のまま）
QString withBookSuffix(const QString &filePath);
/// 保存ダイアログで選んだパスに拡張子が無ければ、選んだ絞り込みに応じて .db / .ybb / .sbk を付ける
QString pathForSaving(const QString &filePath, const QString &selectedFilter);
/// 定跡ファイルを開くダイアログの絞り込み（定跡ファイル .db/.ybb/.sbk/.bin・個別形式・すべてのファイル）
QString fileFilter();
/// 定跡ファイルをマージするダイアログの絞り込み（.db/.ybb/.sbk・個別形式・すべてのファイル。読み取り専用の .bin は除く）
QString mergeFileFilter();
/// 定跡ファイルを保存するダイアログの絞り込み（.db・.ybb・.sbk・すべてのファイル）
QString saveFileFilter();
/// 現在のファイルパスに対応する保存ダイアログの既定の絞り込み
QString saveFilterFor(const QString &currentPath);

/// 現在のオンザフライ自動切替閾値（バイト）
qint64 onTheFlyThresholdBytes();
/// テスト専用: オンザフライ切替閾値を一時変更する（<= 0 で既定値へ戻す）
void setOnTheFlyThresholdBytesForTesting(qint64 bytes);
} // namespace JosekiBookFile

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

    /// コーデックから不変条件を保ったまま高速に JosekiBook を構築する公開ビルダー
    class Builder
    {
    public:
        explicit Builder(JosekiBook &book);

        void reservePositions(qsizetype count);
        quint32 encodeMoveBytes(QByteArrayView text);
        quint32 storeComment(const QString &comment);
        void appendCommentLine(quint32 &commentIndex, const QString &text);
        bool hasPositionKey(const QByteArray &key) const;

        /// 新規局面としてそのまま登録する（重複キーは false）
        bool insertUniquePosition(QByteArray key, int ply, MoveList moves);
        /// .db 形式向け: 同一キー・同一手数なら重複指し手を除いて追記、異手数なら別グループとして追加する
        void addGroupedMoves(const QByteArray &key, int ply, MoveList moves, QSet<quint32> moveCodes);
        /// .sbk 形式向け: 既存局面があれば主配列へ重複指し手を除いて追記する
        void mergeIntoPrimary(const QByteArray &key, int ply, const MoveList &moves);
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

        JosekiBook &m_book;
        QHash<QByteArray, RepeatedPosition> m_repeated;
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

/**
 * @brief 読み取り専用の定跡スナップショット値型（全件メモリ保持型・オンザフライ参照型を透過的に扱う）
 *
 * 対局（MatchStartOptions / JosekiMovePicker）や棋譜展開・定跡外れ検出（JosekiLines）へ渡す。
 * JosekiBook からの暗黙変換を備えており、既存の呼び出し側を壊さずにオンザフライ定跡へ対応する。
 */
class JosekiBookView
{
public:
    JosekiBookView() = default;
    /// 編集可能なインメモリ定跡からのスナップショット（暗黙変換可）
    JosekiBookView(JosekiBook book) : m_storage(std::move(book)) {}
    /// オンザフライ／読み取り専用参照元からのスナップショット
    explicit JosekiBookView(std::shared_ptr<const JosekiBookSource> source);

    bool isReadOnly() const;
    bool isEmpty() const;
    /// 総局面数（オンザフライで不明な場合は std::nullopt）
    std::optional<int> knownPositionCount() const;
    int positionCount() const { return knownPositionCount().value_or(0); }

    bool contains(const QString &sfen) const;
    QString registeredSfen(const QString &sfen) const;
    QList<int> registeredPlies(const QString &sfen) const;
    QList<JosekiMove> movesAt(const QString &sfen) const;
    QList<JosekiMove> movesAt(const Position &position) const;
    JosekiPositionLookup lookupPosition(const QString &sfen) const;
    bool hasMove(const QString &sfen, const QString &usiMove) const;
    QString leadingMove(const QString &sfen) const;

private:
    std::variant<JosekiBook, std::shared_ptr<const JosekiBookSource>> m_storage;
};

/// 定跡ファイルの読み込み結果（ワーカースレッドで作り、メインスレッドで使う値）
struct JosekiLoadResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    JosekiBook book;
    /// オンザフライ／読み取り専用で開いた場合の参照元（非 null のとき book は空）
    std::shared_ptr<const JosekiBookSource> readOnlySource;

    bool isReadOnly() const { return readOnlySource != nullptr; }
};

/// 定跡ファイルの保存結果
struct JosekiSaveResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    int savedCount = 0;  ///< 書いた局面の登録（sfen 行）の数
};

#endif // JOSEKIBOOK_H
