#ifndef ENGINESEARCHSTATUS_H
#define ENGINESEARCHSTATUS_H

/// @file enginesearchstatus.h
/// @brief エンジンの探索状況（info 1行の探索中の手・深さ・ノード数・NPS・ハッシュ使用率）

#include <QMetaType>
#include <QtGlobal>
#include <optional>

#include "pvtext.h"

/**
 * @brief エンジンの探索状況（情報欄に出す値）
 *
 * 数値や探索中の手は構造化データのまま持ち、表記（漢字・英語・定跡割合・3桁区切り・百分率）は
 * 表示する側（EngineInfoWidget）が決める。
 * info 1行ぶんを1回で知らせる。info に含まれなかった項目は「無し」（-1・空）で、受け手は前の値を残す。
 */
struct EngineSearchStatus {
    /// 探索中の手（1手分の PvText と、定跡手なら採択率）
    struct SearchedMove {
        PvText move;                     ///< 1手分の PvText（局面と指し手。無効なら空）
        std::optional<double> bookRatio; ///< 定跡手の採択率（0〜100。定跡手でなければ nullopt）

        bool isValid() const { return move.moveCount() > 0; }

        bool operator==(const SearchedMove& other) const
        {
            return move == other.move && bookRatio == other.bookRatio;
        }
        bool operator!=(const SearchedMove& other) const { return !(*this == other); }
    };

    SearchedMove searchedMove; ///< 探索中の手（無ければ無効）
    int depth = -1;            ///< 探索の深さ
    int seldepth = -1;         ///< 選択的探索の深さ
    qint64 nodes = -1;         ///< 探索したノード数
    qint64 nps = -1;           ///< 1秒あたりのノード数
    int hashfull = -1;         ///< ハッシュの使用率（パーミル。info に無ければ -1）

    /// next の項目のうち info に含まれていたものだけを重ねる（ハッシュの使用率は毎回置き換える）
    void merge(const EngineSearchStatus& next)
    {
        if (next.searchedMove.isValid()) searchedMove = next.searchedMove;
        if (next.depth >= 0) {
            depth = next.depth;
            seldepth = next.seldepth;
        }
        if (next.nodes >= 0) nodes = next.nodes;
        if (next.nps >= 0) nps = next.nps;
        hashfull = next.hashfull;
    }

    bool operator==(const EngineSearchStatus& other) const
    {
        return searchedMove == other.searchedMove && depth == other.depth && seldepth == other.seldepth
            && nodes == other.nodes && nps == other.nps && hashfull == other.hashfull;
    }
    bool operator!=(const EngineSearchStatus& other) const { return !(*this == other); }
};

Q_DECLARE_METATYPE(EngineSearchStatus)

#endif // ENGINESEARCHSTATUS_H
