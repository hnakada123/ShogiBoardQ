#ifndef KIFUANALYSISFILTER_H
#define KIFUANALYSISFILTER_H

/// @file kifuanalysisfilter.h
/// @brief 棋譜解析の結果の表に出す手の絞り込み

#include "kifuanalysisrow.h"

/**
 * @brief 結果の表に出す手の条件（どの手か × どちらの手番か）
 *
 * 表の「表示する手」「手番」と、まとめの判定の数（「後手の疑問手」など）が作る。
 * 開始局面の行は、手番を絞らず、判定でも絞らないときだけ出す。
 */
struct KifuAnalysisFilter {
    /// どの手を出すか
    enum class Moves {
        All,      ///< すべての手
        Judged,   ///< 判定（緩手・疑問手・悪手）のついた手
        NotBest,  ///< エンジンの最善手と違う手（最善手と比べられた手のうち）
        Quality,  ///< quality の判定の手だけ（まとめの判定の数から選ぶ）
    };
    /// どちらの手番の手を出すか
    enum class Side { Both, Black, White };

    Moves moves = Moves::All;
    Side side = Side::Both;
    KifuAnalysisRow::MoveQuality quality = KifuAnalysisRow::MoveQuality::None;  ///< moves が Quality のときの判定

    /// 何も絞っていない
    bool isAll() const { return moves == Moves::All && side == Side::Both; }

    /// 1つの判定だけを出す（まとめの判定の数から選んだ）
    static KifuAnalysisFilter onlyQuality(Side side, KifuAnalysisRow::MoveQuality quality)
    {
        KifuAnalysisFilter filter;
        filter.moves = Moves::Quality;
        filter.side = side;
        filter.quality = quality;
        return filter;
    }

    /// row を出すか
    bool accepts(const KifuAnalysisRow& row) const
    {
        const std::optional<Turn> mover = row.mover();
        if (side != Side::Both) {
            if (!mover) return false;
            if ((*mover == Turn::Black) != (side == Side::Black)) return false;
        }
        switch (moves) {
        case Moves::All: return true;
        case Moves::Judged: return row.moveQuality() != KifuAnalysisRow::MoveQuality::None;
        case Moves::NotBest: return row.hasComparableCandidate() && !row.matchesCandidate();
        case Moves::Quality: return row.moveQuality() == quality && quality != KifuAnalysisRow::MoveQuality::None;
        }
        return true;
    }

    bool operator==(const KifuAnalysisFilter& other) const
    {
        return moves == other.moves && side == other.side
            && (moves != Moves::Quality || quality == other.quality);
    }
    bool operator!=(const KifuAnalysisFilter& other) const { return !(*this == other); }
};

#endif // KIFUANALYSISFILTER_H
