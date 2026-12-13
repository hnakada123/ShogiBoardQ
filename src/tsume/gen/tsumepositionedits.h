#ifndef TSUMEPOSITIONEDITS_H
#define TSUMEPOSITIONEDITS_H

/// @file tsumepositionedits.h
/// @brief 詰将棋の候補局面の盤面編集と余詰リペア（純粋局面演算）

#include "tsumeedittypes.h"

#include <QList>
#include <QString>

#include <random>

/// いまある攻方手番の局面を少し変えて、別の候補局面を作る操作。
/// 手を戻して作る操作（逆算）は TsumeRetrogradeOps。
namespace TsumePositionEdits {

using Limits = TsumeEditBoard::Limits;
using Candidate = TsumeEditBoard::Candidate;
using Cook = TsumeEditBoard::Cook;

/// 攻方手番の局面に対して駒の移動・追加・削除・駒種変更・成不成・持駒調整を行う。
QList<Candidate> generateMutations(const QString& sfen, const Limits& limits,
                                   int maxCandidates, std::mt19937_64& rng);

/// 余詰の攻手 cook.cookMove を阻止し、作意の攻手 cook.mainMove を活かす標的型リペア候補を生成する。
/// 余詰が手順の途中（cook.path が空でない）なら、余詰のある局面を編集し、その編集を開始局面 sfen に戻す。
/// 候補にするのは、編集した開始局面から同じ手順を王手の連続のまま指せて、編集したとおりの局面に着き、
/// そこで作意の攻手が王手として指せるものだけ（開始局面から盤にある駒と持ち駒だけを変えられる）。
QList<Candidate> generateCookRepairs(const QString& sfen, const Cook& cook, const Limits& limits,
                                     int maxCandidates, std::mt19937_64& rng, bool frequent = false);

} // namespace TsumePositionEdits

#endif // TSUMEPOSITIONEDITS_H
