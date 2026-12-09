#ifndef TSUMEPROOFDOMINANCE_H
#define TSUMEPROOFDOMINANCE_H

/// @file tsumeproofdominance.h
/// @brief 証明数探索（df-pn）の証明駒・反証駒および盤鍵計算（状態非依存の純粋演算）

#include "position.h"
#include "tsumeprooftable.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TsumeProof {

/// 最大 3 本の中断フラグをポーリングなしで一括監視する軽量グループ
struct StopGroup {
    std::array<const std::atomic_bool*, 3> flags{{nullptr, nullptr, nullptr}};

    bool isStopped() const noexcept
    {
        for (const std::atomic_bool* flag : flags) {
            if (flag != nullptr && flag->load(std::memory_order_relaxed)) return true;
        }
        return false;
    }
};

/// 証明駒・反証駒・Site 計算を局面への読み取り専用参照だけで行う純粋ヘルパ群
namespace HandDominanceCalculator {

inline std::uint64_t keyOf(const shogi::Position& pos) noexcept
{
    const auto k = pos.position_key();
    return k == 0 ? 1 : k;
}

inline int handKind(shogi::PieceType type) noexcept
{
    return static_cast<int>(shogi::unpromote(type)) - 1;
}

inline shogi::PieceType handPiece(int kind) noexcept
{
    return static_cast<shogi::PieceType>(kind + 1);
}

inline int totalHandCount(const shogi::Position& pos, shogi::Color attacker, int kind) noexcept
{
    const shogi::PieceType pt = handPiece(kind);
    return pos.hand_count(attacker, pt) + pos.hand_count(shogi::opposite(attacker), pt);
}

inline Site siteOf(const shogi::Position& pos, shogi::Color attacker) noexcept
{
    Site site;
    const std::uint64_t board = pos.board_key();
    site.board = board == 0 ? 1 : board;
    for (int kind = 0; kind < Hand::kKinds; ++kind) {
        site.hand.set(kind, pos.hand_count(attacker, handPiece(kind)));
    }
    return site;
}

inline Site siteAfter(const shogi::Position& childPos, const Site& parentSite,
                      const shogi::Move& move, int captured, bool attack) noexcept
{
    Site next = parentSite;
    const std::uint64_t board = childPos.board_key();
    next.board = board == 0 ? 1 : board;
    if (attack) {
        if (move.drop) next.hand.remove(handKind(move.piece));
        else if (captured != 0) next.hand.add(handKind(shogi::piece_type(captured)));
    }
    return next;
}

inline Hand withDefenderLimits(const shogi::Position& pos, shogi::Color attacker,
                               Hand proofHand, Hand attackerHand) noexcept
{
    const shogi::Color defender = shogi::opposite(attacker);
    for (int kind = 0; kind < Hand::kKinds; ++kind) {
        if (pos.hand_count(defender, handPiece(kind)) == 0 && attackerHand.count(kind) > proofHand.count(kind)) {
            proofHand.set(kind, attackerHand.count(kind));
        }
    }
    return proofHand;
}

inline Hand computeAttackLeafDisproofHand(const shogi::Position& pos, shogi::Color attacker,
                                          const Site& site) noexcept
{
    Hand dh = site.hand;
    const int defKingSq = pos.find_king(shogi::opposite(attacker));
    if (defKingSq < 0) return dh;
    const shogi::Bitboard empty = ~pos.occupied();
    for (int k = 0; k < Hand::kKinds; ++k) {
        if (site.hand.count(k) != 0) continue;
        const int tot = totalHandCount(pos, attacker, k);
        if (tot == 0) continue;
        const shogi::PieceType pt = handPiece(k);
        if ((pos.check_targets(pt, attacker, defKingSq, pos.occupied()) & empty).none()) {
            dh.set(k, tot);
        }
    }
    return dh;
}

template <typename ChildT>
inline Hand computeAttackNodeDisproofHand(const shogi::Position& pos, shogi::Color attacker,
                                          const Site& site,
                                          const std::vector<shogi::Move>& moves,
                                          const std::vector<ChildT>& children) noexcept
{
    const int defKingSq = pos.find_king(shogi::opposite(attacker));
    const shogi::Bitboard empty = ~pos.occupied();

    Hand dh;
    for (int k = 0; k < Hand::kKinds; ++k) {
        const int cur = site.hand.count(k);
        const int maxTotal = totalHandCount(pos, attacker, k);
        int limitK = maxTotal;
        if (limitK > cur) {
            for (std::size_t j = 0; j < children.size(); ++j) {
                int childAllowed = children[j].disproofHand.count(k);
                const shogi::Move& mv = moves[j];
                if (mv.drop) {
                    if (handKind(mv.piece) == k) childAllowed = std::min(maxTotal, childAllowed + 1);
                } else {
                    const int cap = pos.piece_at(mv.to);
                    if (cap != 0 && handKind(shogi::piece_type(cap)) == k) {
                        childAllowed = std::max(0, childAllowed - 1);
                    }
                }
                if (childAllowed < limitK) limitK = childAllowed;
                if (limitK <= cur) {
                    limitK = cur;
                    break;
                }
            }
        }
        if (cur == 0 && limitK > 0 && defKingSq >= 0) {
            const shogi::PieceType pt = handPiece(k);
            if ((pos.check_targets(pt, attacker, defKingSq, pos.occupied()) & empty).any()) {
                limitK = 0;
            }
        }
        dh.set(k, std::clamp(limitK, cur, maxTotal));
    }
    return dh;
}

inline Hand computeDefenseDisproofHand(const shogi::Position& pos, shogi::Color attacker,
                                       const Site& site, const shogi::Move& refuterMove,
                                       Hand refuterDisproofHand) noexcept
{
    Hand dh = refuterDisproofHand;
    if (refuterMove.drop) {
        const int dk = handKind(refuterMove.piece);
        const int cap = std::max(0, totalHandCount(pos, attacker, dk) - 1);
        if (dh.count(dk) > cap) dh.set(dk, cap);
    }
    for (int k = 0; k < Hand::kKinds; ++k) {
        const int maxT = totalHandCount(pos, attacker, k);
        const int cur = site.hand.count(k);
        dh.set(k, std::clamp(dh.count(k), cur, maxT));
    }
    return dh;
}

} // namespace HandDominanceCalculator

} // namespace TsumeProof

#endif // TSUMEPROOFDOMINANCE_H
