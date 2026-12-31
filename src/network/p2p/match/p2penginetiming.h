#ifndef P2PENGINETIMING_H
#define P2PENGINETIMING_H

/// @file p2penginetiming.h
/// @brief P2P対局で自分の手を指すエンジンに渡す持ち時間

#include "matchtimesource.h"
#include "shogitypes.h"

namespace P2p {
class Match;
}

namespace P2pEngineTiming {

/// 双方が署名した手順の残り時間と自分の手番の経過時間から、side が考える go の時間を作る（match が無ければ既定の値）
MatchSearchTiming snapshot(const P2p::Match* match, Turn side, bool pondering);

} // namespace P2pEngineTiming

#endif // P2PENGINETIMING_H
