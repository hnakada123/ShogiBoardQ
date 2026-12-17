/// @file shogiinforecord.cpp
/// @brief 思考の表の1行の実装

#include "shogiinforecord.h"

#include "kifupresentation.h"
#include "pvtext.h"

#include <utility>

ShogiInfoRecord::ShogiInfoRecord(ThinkingInfoRow row)
    : m_row(std::move(row))
{
}

bool ShogiInfoRecord::hasSameContent(const ThinkingInfoRow& a, const ThinkingInfoRow& b)
{
    // 頻繁に変わる項目を先に比べる
    return a.score == b.score && a.multipv == b.multipv && a.depth == b.depth
        && a.timeMs == b.timeMs && a.nodes == b.nodes && a.pv == b.pv
        && a.lastUsiMove == b.lastUsiMove;
}

bool ShogiInfoRecord::hasSameContent(const ThinkingInfoRow& row) const
{
    return hasSameContent(m_row, row);
}

// 表の描画のたびに呼ばれる。表記の設定が変わらなければ前に作った文字列を返す。
// ツールチップ用（移動元をすべて付ける）は使うときに作る。
QString ShogiInfoRecord::displayPv(bool fullOrigin) const
{
    return m_display.text(0, fullOrigin, [this, fullOrigin] { return KifuPresentation::pv(m_row.pv, fullOrigin); });
}
