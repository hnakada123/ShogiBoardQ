#ifndef RETROGRADEFRONTIER_H
#define RETROGRADEFRONTIER_H

/// @file retrogradefrontier.h
/// @brief 逆算探索の手数層別ビームフロンティア（降順スコア不変条件を常時維持）

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <functional>
#include <map>
#include <random>

/**
 * @brief 手数層（plies）ごとにスコア降順でノードを保持するビームフロンティア
 *
 * すべての変更操作（insert / recordExpansion / removeBySfen）の前後で、
 * 各層が常に score 降順に整列されている不変条件を保証する。
 */
class RetrogradeFrontier
{
public:
    struct Node {
        QString sfen;
        QStringList pv;
        int plies = 0;
        int surplusCount = 0;
        int attackPieces = 0;
        int defendBoardPieces = 0;
        int initialKingFile = 0;
        int initialKingRank = 0;
        int cvBin = -1;         ///< 集団変数ビン ID（0..26、未設定時は -1）
        double sacrificeRatio = 0.0;
        double pieceEfficiency = 0.0;
        double baseScore = 0.0; ///< 展開回数 0 のときの基本スコア（展開時の再パース不要）
        double score = 0.0;
        int expansions = 0;
        bool firstMoveUnique = false;
        QString signature;
        QString lineage; ///< 末尾8手系統キー（異系統エクソン・スプライス優先用）
    };

    struct Selection {
        int layerPlies = 0;
        int index = -1;
        bool valid() const { return index >= 0; }
    };

    void clear() { m_layers.clear(); }
    bool empty() const { return m_layers.empty(); }
    int totalNodeCount() const;
    const std::map<int, QList<Node>>& layers() const { return m_layers; }

    /// 系統・系統長上限と beamWidth 上限を守ってノードを挿入し、層を降順に保つ。挿入・置換したら true
    bool insert(const Node& node, int beamWidth);

    /// 楽観スコアがこの手数層の末尾（最小スコア）を上回り、受け入れ見込みがあるか
    bool layerAccepts(int plies, double optimisticScore, int beamWidth) const;

    /// 親ノードを 1 件選ぶ（focusTop=true は上位 3 層からジッタ付き最大、false は全層から 6 件トーナメント）
    Selection chooseParent(bool focusTop,
                           const std::function<double(const Node&, bool)>& effectiveScore,
                           std::mt19937_64& rng, qint64& rngDraws) const;

    /// 選んだノードの展開回数を進め、score を更新して即座に降順ソート不変条件を回復し、更新後ノードのコピーを返す
    Node recordExpansion(const Selection& sel, const std::function<double(int)>& layerPenalty);

    /// 指定手数層から sfen に一致するノードを削除する（空になった層は除去）
    void removeBySfen(int layerPlies, const QString& sfen);

private:
    std::map<int, QList<Node>> m_layers;
};

#endif // RETROGRADEFRONTIER_H
