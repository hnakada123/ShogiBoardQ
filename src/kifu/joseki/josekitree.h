#ifndef JOSEKITREE_H
#define JOSEKITREE_H

/// @file josekitree.h
/// @brief 定跡ツリーの値型データ構造と、上限・合流検出・オンデマンド展開・キャンセル対応の構築器

#include <QHash>
#include <QList>
#include <QMetaType>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>

#include "josekibookview.h"
#include "josekitypes.h"
#include "kifubranchtree.h"
#include "kifupresentation.h"
#include "shogitypes.h"
#include "threadtypes.h"
#include "usimove.h"

namespace JosekiTree {

/// 分岐の優先並び順
enum class SortOrder {
    BookOrder = 0,  ///< 定跡ファイルの順
    Frequency = 1,  ///< 出現頻度の高い順（同率なら評価値の高い順）
    Value = 2,      ///< 評価値の高い順（同率なら出現頻度の高い順）
};

/// ツリー構築の条件（すべて値型。ワーカースレッドへ安全に渡せる）
struct Options {
    static constexpr int kDefaultMaxDepth = 8;
    static constexpr int kMinAutoFitDepth = 4;
    static constexpr int kMinDepth = 1;
    static constexpr int kMaxDepth = 30;
    static constexpr int kDefaultMovesPerPosition = 4;
    static constexpr int kMaxMovesPerPosition = 20;
    static constexpr int kDefaultMaxNodes = 500;
    static constexpr int kMinMaxNodes = 50;
    static constexpr int kHardMaxNodes = 2000;
    static constexpr int kExpandStepPlies = 4;
    static constexpr int kDefaultMainLineMaxSteps = 300;

    QString rootSfen;                                     ///< 起点局面（空なら平手初期局面）
    int rootPly = 0;                                      ///< 起点の手数（開始局面は 0）
    std::optional<UsiMove> rootPreviousMove;              ///< 起点局面に至った直前の手（「同」表記用）
    int maxDepth = kDefaultMaxDepth;                      ///< 起点から展開する基本の深さ
    int maxMovesPerPosition = kDefaultMovesPerPosition;   ///< 1局面あたりの基本最大分岐数
    double minRatioPercent = 0.0;                         ///< 出現比率の下限（%）
    int minFrequency = 0;                                 ///< 出現頻度の下限（出現頻度の無い局面では絞らない）
    int maxNodes = kDefaultMaxNodes;                      ///< ルートを除く同時表示ノード数上限
    SortOrder sortOrder = SortOrder::BookOrder;           ///< 分岐の並び順
    bool checkLeafContinuation = true;                    ///< 深さ上限葉の先読み確認（オンザフライ時は false で I/O 抑制）
    QHash<QString, int> extraDepthByPath;                 ///< 個別展開: pathKey → 許可する深さ上限（ルート基準）
    QSet<QString> showAllMovesPaths;                      ///< 絞り込みを解除して全合法定跡手を出す pathKey
    QSet<QString> expandTranspositionPaths;               ///< 合流先をこの枝でも明示的に展開する pathKey
    QStringList kifuHighlightMoves;                       ///< 現在の棋譜手順のうち起点以降の USI 列（強調用）
    KifuPresentation::Options notationOptions;            ///< 指し手表記設定
    int mainLineMaxSteps = 0;                             ///< 0 より大きいとき、ルートからの前方本線も同時に辿る
    QSet<QString> mainLineVisitedKeys;                    ///< 前方本線の循環停止用（ルート以前の既出局面キー）

    Options normalized() const;
};

/// 定跡ツリー内の1本道（探索履歴・前方本線）の1局面
struct LineStep {
    QString sfen;                          ///< この局面の SFEN
    QString positionKey;                   ///< 循環検出用の正規化局面キー（手数なし）
    int ply = 0;                           ///< 手数（開始局面は 0）
    std::optional<UsiMove> move;           ///< この局面に至った指し手（起点は直前の手または nullopt）
    QString label;                         ///< 表示用ラベル（例: "開始局面", "▲７六歩"）
    QString comment;                       ///< 定跡コメント（棋譜反映時に引き継ぐ）
    bool isBranchPoint = false;            ///< この局面から条件を満たす合法定跡手が2手以上あるか
};

/// 前方本線トレースの条件
struct MainLineOptions {
    QString startSfen;                           ///< 開始局面（空なら平手初期局面）
    int startPly = 0;                            ///< 開始局面の手数
    std::optional<UsiMove> previousMove;         ///< 開始局面に至った直前の手（「同」表記用）
    int maxSteps = Options::kDefaultMainLineMaxSteps; ///< 前方へ辿る最大手数
    double minRatioPercent = 0.0;                ///< 出現比率の下限（%）
    int minFrequency = 0;                        ///< 出現頻度の下限（出現頻度の無い局面では絞らない）
    SortOrder sortOrder = SortOrder::BookOrder;  ///< 第1候補手の選び方
    QSet<QString> visitedPositionKeys;           ///< 既出局面キー（循環停止用）
    KifuPresentation::Options notationOptions;   ///< 指し手表記設定
};

/// 前方本線トレースの結果
struct MainLineResult {
    QList<LineStep> steps;         ///< startSfen の1手先から始まる手順列（startSfen 自体は含まない）
    bool startIsBranchPoint = false; ///< startSfen 自身に条件を満たす合法定跡手が2手以上あるか
    bool stoppedByCycle = false;   ///< 循環（千日手）で停止したか
    bool truncated = false;        ///< maxSteps 上限で停止したか
    bool canceled = false;         ///< キャンセルで中断したか
};

/// 定跡ツリーの1ノード（id == 0 がルート局面、1 以降が定跡手）
struct Node {
    int id = 0;                          ///< Snapshot::nodes の添字
    int parentId = -1;                   ///< 親ノード ID（ルートは -1）
    int depth = 0;                       ///< ルートからの深さ（ルートは 0）
    int ply = 0;                         ///< 画面表示手数（rootPly + depth）
    QString pathKey;                     ///< ルートからの USI 手順（空白区切り。ルートは空）
    QString beforeSfen;                  ///< 指す前の局面 SFEN（ルートは空）
    QString afterSfen;                   ///< 指した後の局面 SFEN（ルートは起点局面）
    QString positionKey;                 ///< afterSfen の正規化局面キー（手数なし）
    Turn mover = Turn::Black;            ///< 指した手番（ルートは次に指す手番）
    QString label;                       ///< ノード枠に表示する指し手表記
    QString tooltipMove;                 ///< ツールチップ用の指し手表記
    QString nextMoveLabel;               ///< 予想応手の表記（無ければ空）
    JosekiMove bookMove;                 ///< 定跡エントリ（ルートは空）
    std::optional<double> ratioPercent;  ///< 親局面の出現頻度合計に対する割合（%）
    QList<int> children;                 ///< 子ノード ID（優先順）
    int omittedChildCount = 0;           ///< 絞り込みで省略された合法定跡手の数
    bool isTransposition = false;        ///< 別手順で既出の局面へ合流したノード
    int transpositionTargetId = -1;      ///< 合流元の先発ノード ID（無ければ -1）
    bool isCycle = false;                ///< 先祖局面へ戻った循環ノード
    bool reachedDepthLimit = false;      ///< 深さ上限で展開を止めた葉
    bool hasUnexpandedChildren = false;  ///< さらに展開できる可能性があるか
    bool continuationKnown = false;      ///< hasUnexpandedChildren が実測済みか（false はオンザフライ推定）
    bool onCurrentKifuPath = false;      ///< 現在の棋譜手順上にあるか
};

/// 構築結果のスナップショット（値型・ワーカースレッドから UI スレッドへ渡す）
struct Snapshot {
    QList<Node> nodes;                        ///< nodes[0] がルート（空のときは構築対象なし）
    std::optional<UsiMove> rootPreviousMove;  ///< 起点局面に至った直前の手（「同」表記用）
    bool canceled = false;                    ///< キャンセルで中断した
    bool truncated = false;        ///< maxNodes 上限で一部打ち切った
    bool bookReadOnly = false;     ///< オンザフライ／読み取り専用定跡から構築した
    int transpositionCount = 0;    ///< 合流で展開を止めた箇所の数
    int cycleCount = 0;            ///< 循環で展開を止めた箇所の数
    qint64 elapsedMs = 0;          ///< 構築にかかった時間（ms）
    QList<LineStep> forwardMainLine; ///< ルートの1手先から始まる前方本線（Options::mainLineMaxSteps > 0 のとき計算）
    bool rootIsBranchPoint = false;  ///< ルート局面自身に条件を満たす合法定跡手が2手以上あるか
    bool forwardMainLineTruncated = false; ///< 前方本線が上限手数で止まったか

    bool isEmpty() const { return nodes.isEmpty(); }
    int moveNodeCount() const { return nodes.size() > 1 ? static_cast<int>(nodes.size() - 1) : 0; }
    const Node *nodeAt(int id) const
    {
        return (id >= 0 && id < nodes.size()) ? &nodes.at(id) : nullptr;
    }

    /// ルートから nodeId までのノード ID 列（ルートを含む。無効なら空）
    QList<int> pathNodeIds(int nodeId) const;
    /// ルートから nodeId までの USI 指し手列（ルートは空）
    QStringList usiMovesTo(int nodeId) const;
    /// pathKey に一致するノード ID（無ければ -1）
    int findByPathKey(const QString &pathKey) const;
    /// 選択ノードまでの手順（または選択ノード配下の部分木）を棋譜マージ用の SubtreeEntry 列へ変換する
    QList<KifuBranchTree::SubtreeEntry> toSubtreeEntries(int targetNodeId, bool includeDescendants) const;
};

/// pathKey の結合ヘルパ（親が空なら usiMove そのまま、そうでなければ空白区切り）
QString appendPathKey(const QString &parentPathKey, const QString &usiMove);

/**
 * @brief 定跡データから幅優先（BFS）で部分木を構築する
 *
 * 巨大定跡（オンザフライ含む）でもメモリと時間を一定上限に収めるため、
 * 焦点局面からの深さ・分岐数・比率・ノード数上限を守りつつ構築する。
 * GUI に触れないためワーカースレッドから安全に呼べる。
 */
[[nodiscard]] Snapshot build(const JosekiBookView &book, const Options &options, const CancelFlag &cancel = {});

/// 開始局面から指定条件の第1候補手を1本道で終端（または循環・上限）まで辿る
[[nodiscard]] MainLineResult traceMainLine(const JosekiBookView &book,
                                           const MainLineOptions &options,
                                           const CancelFlag &cancel = {});

/// 棋譜アンカー局面から探索トレイル（trailSteps）を経由して snapshot 内の targetNodeId（および任意で子孫）までの
/// 棋譜マージ用 SubtreeEntry 列を構築する。trailSteps が空なら Snapshot::toSubtreeEntries と同等。
[[nodiscard]] QList<KifuBranchTree::SubtreeEntry> buildSubtreeEntries(
    const QString &anchorSfen,
    const std::optional<UsiMove> &anchorPreviousMove,
    const QList<LineStep> &trailSteps,
    const Snapshot &snapshot,
    int targetNodeId,
    bool includeDescendants);

} // namespace JosekiTree

Q_DECLARE_METATYPE(JosekiTree::Snapshot)

#endif // JOSEKITREE_H
