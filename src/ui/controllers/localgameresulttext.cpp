/// @file localgameresulttext.cpp
/// @brief 終局の結果を帯に出す文の実装

#include "localgameresulttext.h"

#include <optional>

namespace {

/// 1人で指した人間の側（人間同士・エンジン同士なら nullopt）
std::optional<Turn> soleHuman(const MatchPlayers& players)
{
    if (!players.hasHuman() || !players.hasEngine()) return std::nullopt;
    return players.isHuman(Turn::Black) ? Turn::Black : Turn::White;
}

/// side が使った時間の累計（消費時間を記録した行が無ければ -1）
qint64 usedTimeMs(const RecordLine& line, Turn side)
{
    for (auto it = line.entries.crbegin(); it != line.entries.crend(); ++it)
        if (it->mover == side && it->time.valid) return it->time.totalMs;
    return -1;
}

} // namespace

GameResultContent LocalGameResultText::content(const MatchGameEndInfo& info, const MatchPlayers& players,
                                               const RecordLine& line, bool handicapNames)
{
    GameResultContent content;
    const std::optional<Turn> human = soleHuman(players);
    if (human && !MatchEnding::isDraw(info.cause))
        content.tone = info.loser == *human ? GameResultContent::Tone::Loss : GameResultContent::Tone::Win;
    content.title = title(info, players, handicapNames);
    content.detail = tr("%1・%2手").arg(reason(info, handicapNames)).arg(line.moveCount());
    if (const qint64 usedMs = human ? usedTimeMs(line, *human) : -1; usedMs >= 0) {
        const qint64 seconds = usedMs / 1000;
        content.detail += tr("・消費時間 %1分%2秒").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
    }
    return content;
}

QString LocalGameResultText::title(const MatchGameEndInfo& info, const MatchPlayers& players, bool handicapNames)
{
    if (MatchEnding::isDraw(info.cause)) return tr("引き分け");
    if (const std::optional<Turn> human = soleHuman(players))
        return info.loser == *human ? tr("あなたの負け") : tr("あなたの勝ち");
    if (handicapNames) return info.loser == Turn::Black ? tr("上手の勝ち") : tr("下手の勝ち");
    return info.loser == Turn::Black ? tr("後手の勝ち") : tr("先手の勝ち");
}

QString LocalGameResultText::reason(const MatchGameEndInfo& info, bool handicapNames)
{
    const auto name = [handicapNames](Turn side) {
        if (handicapNames) return side == Turn::Black ? tr("下手") : tr("上手");
        return side == Turn::Black ? tr("先手") : tr("後手");
    };
    const QString loser = name(info.loser);
    switch (info.cause) {
    case MatchCause::Resignation:
        return tr("%1の投了").arg(loser);
    case MatchCause::Timeout:
        return tr("%1の時間切れ").arg(loser);
    case MatchCause::IllegalMove:
        return tr("%1の反則負け").arg(loser);
    case MatchCause::OuteSennichite:
        return tr("%1の連続王手の千日手").arg(loser);
    case MatchCause::NyugyokuWin:
        return tr("%1の入玉宣言").arg(name(info.loser == Turn::Black ? Turn::White : Turn::Black));
    case MatchCause::Sennichite:
        return tr("千日手");
    case MatchCause::Jishogi:
        return tr("持将棋");
    case MatchCause::MaxMoves:
        return tr("最大手数に到達");
    case MatchCause::Checkmate:
        return tr("詰み");
    case MatchCause::AgreedDraw:
    case MatchCause::BreakOff:
        break;
    }
    return tr("対局終了");
}
