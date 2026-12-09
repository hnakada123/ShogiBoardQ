#ifndef KIFUBRANCHNODE_H
#define KIFUBRANCHNODE_H

/// @file kifubranchnode.h
/// @brief 分岐ツリーノードクラスの定義

#include <QString>
#include <QList>

#include <memory>
#include <optional>
#include <vector>

#include "recordentry.h"
#include "shogimove.h"
#include "shogiposition.h"

#include "terminaltype.h"
#include "recordtime.h"

/**
 * @brief 分岐ツリーのノードクラス
 *
 * 棋譜の1手（または開始局面）を表すノード。子（分岐）を所有し、ルートは KifuBranchTree が所有する。
 * 疎な注釈（コメント・しおり・独自終局文・明示SFEN）は必要なノードだけ確保し、
 * 局面はルートおよび一定手数ごとのチェックポイントからオンデマンド差分適用で復元する。
 * 木の形（親子・並び・手数・ID）を変えられるのは KifuBranchTree だけ。
 */
class KifuBranchNode
{
public:
    /// 局面チェックポイントを保持する手数間隔
    static constexpr int kCheckpointInterval = 64;

    /// 疎に付与される注釈・明示 SFEN（通常のノードでは未確保）
    struct NodeAnnotations {
        QString comment;
        QString bookmark;
        QString terminalText;
        QString explicitSfen;
    };

    KifuBranchNode();
    ~KifuBranchNode();
    KifuBranchNode(const KifuBranchNode&) = delete;
    KifuBranchNode& operator=(const KifuBranchNode&) = delete;

    // --- ノード識別 ---

    /// この行の完全なスナップショット（指した手か終局とコメント・しおり・SFEN）
    RecordEntry record() const;
    /// 事前に計算済みの局面 SFEN を指定して RecordEntry を組み立てる（ライン一括出力用）
    RecordEntry recordWithSfen(const QString& resolvedSfen) const;

    int nodeId() const { return m_nodeId; }

    // --- 手数・指し手情報 ---

    /// 手数を取得（0=開始局面、1以降=指し手）
    int ply() const { return m_ply; }

    // --- 行の値 ---

    /// 表示テキストを取得（例: "▲７六歩(77)"）
    QString displayText() const { return m_displayText; }

    /// この局面の Position をチェックポイントからオンデマンド復元して返す
    std::optional<Position> position() const;

    /// この局面のSFENを取得（チェックポイント＋差分適用または明示SFEN）
    QString sfen() const;

    /// この手を表すShogiMoveを取得（ply=0や終局手は無効）
    ShogiMove move() const { return m_move; }

    QString comment() const { return m_annotations ? m_annotations->comment : QString(); }

    QString bookmark() const { return m_annotations ? m_annotations->bookmark : QString(); }

    QString terminalText() const { return m_annotations ? m_annotations->terminalText : QString(); }

    QString terminalLabel(bool translated = false) const
    {
        if (m_terminal == TerminalType::Custom) return terminalText();
        return translated ? TerminalTypes::displayLabel(m_terminal) : TerminalTypes::label(m_terminal);
    }

    QString timeText() const { return m_time.toText(); }
    const RecordTime& time() const { return m_time; }

    TerminalType terminalType() const { return m_terminal; }

    Turn mover() const { return m_mover; }
    Turn terminalSide() const { return m_mover; }

    // --- ツリー構造 ---

    /// 親ノードを取得（nullptr=ルート）
    KifuBranchNode* parent() const { return m_parent; }

    /// 子ノード（分岐。先頭ほど本譜側）の一覧
    QList<KifuBranchNode*> children() const;
    int childCount() const { return static_cast<int>(m_children.size()); }
    KifuBranchNode* childAt(int index) const;
    /// child が何番目の子か（子でなければ -1）
    int indexOfChild(const KifuBranchNode* child) const;

    // --- クエリ ---

    /// 親の最初の子かどうか（祖先は見ない。入れ子分岐内の先頭子でも true になる）
    /// 表示上の「本譜」判定には KifuNavigationState::isOnMainLine() を使うこと
    bool isMainLine() const;

    /// 終局手かどうか
    bool isTerminal() const { return m_terminal != TerminalType::None; }

    /// 盤面を変化させる指し手か（終局手やply=0でない）
    bool isActualMove() const { return !isTerminal() && m_ply > 0; }

    /// 分岐があるかどうか（子が2つ以上）
    bool hasBranch() const { return m_children.size() > 1; }

private:
    friend class KifuBranchTree;
    friend class KifuBranchTreeBuilder;   ///< 読み込んだ棋譜の開始局面のコメント・しおりを置く
    friend class KifuDocument;            ///< コメント・しおりの編集
#ifdef SHOGIBOARDQ_TESTING
    friend struct KifuBranchNodeTestAccess;   ///< テストで行の値を直接置く（tests/branchtree_test_util.h）
#endif

    NodeAnnotations& ensureAnnotations();
    void compactAnnotations();

    void setComment(const QString& comment);
    void setBookmark(const QString& bookmark);
    void setTerminalText(const QString& text);
    void setExplicitSfen(const QString& sfen);
    void setDisplayText(const QString& text) { m_displayText = text; }
    void setTime(const RecordTime& time) { m_time = time; }
    void setCheckpointPosition(const Position& pos);

    /// 子を末尾に加える（child の親・手数をこのノードに合わせる）
    KifuBranchNode* appendChild(std::unique_ptr<KifuBranchNode> child);
    /// 子を外して返す（子でなければ nullptr）
    std::unique_ptr<KifuBranchNode> takeChild(const KifuBranchNode* child);
    /// 子の並び順を変える。子でない場合や範囲外は何もしない
    bool moveChild(const KifuBranchNode* child, int index);

    int m_nodeId = -1;                                         ///< ノードID（ツリー内で一意）
    int m_ply = 0;                                             ///< 手数（0=開始局面）
    ShogiMove m_move;                                          ///< 指し手
    RecordTime m_time;                                         ///< 消費時間
    QString m_displayText;                                     ///< 棋譜表記
    TerminalType m_terminal = TerminalType::None;              ///< 終局種別
    Turn m_mover = Turn::Black;                                ///< 指した側／終局記録側
    std::unique_ptr<NodeAnnotations> m_annotations;            ///< 疎な注釈・明示SFEN
    std::unique_ptr<Position> m_checkpointPos;                 ///< ルート・チェックポイント局面
    KifuBranchNode* m_parent = nullptr;                        ///< 親ノード（非所有）
    std::vector<std::unique_ptr<KifuBranchNode>> m_children;   ///< 子ノード（所有）
};

#endif // KIFUBRANCHNODE_H
