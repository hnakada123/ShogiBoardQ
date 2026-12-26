/// @file retrogradefrontier.cpp
/// @brief 逆算探索の手数層別ビームフロンティアの実装

#include "retrogradefrontier.h"

#include "tsumeeditrandom.h"

#include <algorithm>
#include <utility>
#include <vector>

int RetrogradeFrontier::totalNodeCount() const
{
    int count = 0;
    for (const auto& [plies, list] : m_layers) count += static_cast<int>(list.size());
    return count;
}

bool RetrogradeFrontier::insert(const Node& node, int beamWidth)
{
    auto& layer = m_layers[node.plies];
    for (const Node& existing : std::as_const(layer)) {
        if (existing.sfen == node.sfen) return false;
    }

    // 同一系統（signature）の過集中を防ぐ（1系統最大2個）
    int sameSigCount = 0;
    int worstSameSigIdx = -1;
    int sameLineageCount = 0;
    int worstSameLineageIdx = -1;
    for (int i = 0; i < layer.size(); ++i) {
        if (layer.at(i).signature == node.signature) {
            ++sameSigCount;
            if (worstSameSigIdx < 0 || layer.at(i).score < layer.at(worstSameSigIdx).score) {
                worstSameSigIdx = i;
            }
        }
        if (!node.lineage.isEmpty() && layer.at(i).lineage == node.lineage) {
            ++sameLineageCount;
            if (worstSameLineageIdx < 0 || layer.at(i).score < layer.at(worstSameLineageIdx).score) {
                worstSameLineageIdx = i;
            }
        }
    }

    const int lineageCap = beamWidth >= 12 ? std::max(3, beamWidth / 3) : 0;
    if (sameSigCount >= 2 && worstSameSigIdx >= 0) {
        if (node.score <= layer.at(worstSameSigIdx).score) return false;
        layer[worstSameSigIdx] = node;
    } else if (lineageCap > 0 && sameLineageCount >= lineageCap && worstSameLineageIdx >= 0) {
        if (node.score <= layer.at(worstSameLineageIdx).score) return false;
        layer[worstSameLineageIdx] = node;
    } else {
        layer.append(node);
    }

    std::sort(layer.begin(), layer.end(),
              [](const Node& a, const Node& b) { return a.score > b.score; });
    while (layer.size() > beamWidth) layer.removeLast();
    return true;
}

bool RetrogradeFrontier::layerAccepts(int plies, double optimisticScore, int beamWidth) const
{
    const auto it = m_layers.find(plies);
    if (it == m_layers.end() || it->second.size() < beamWidth) return true;
    return optimisticScore > it->second.last().score;
}

RetrogradeFrontier::Selection RetrogradeFrontier::chooseParent(
    bool focusTop, const std::function<double(const Node&, bool)>& effectiveScore,
    std::mt19937_64& rng, qint64& rngDraws) const
{
    Selection chosen;
    if (focusTop) {
        double bestScore = -1e18;
        int inspectedLayers = 0;
        constexpr double kJitter = 28.0;
        for (auto rit = m_layers.rbegin(); rit != m_layers.rend() && inspectedLayers < 3; ++rit, ++inspectedLayers) {
            const auto& list = rit->second;
            for (int i = 0; i < list.size(); ++i) {
                const double effective = effectiveScore(list.at(i), true) + kJitter * TsumeEditRandom::randUnit(rng);
                ++rngDraws;
                if (effective > bestScore) {
                    bestScore = effective;
                    chosen = Selection{rit->first, i};
                }
            }
        }
        return chosen;
    }

    std::vector<std::pair<int, int>> allRefs;
    for (const auto& [plies, list] : m_layers) {
        for (int i = 0; i < list.size(); ++i) allRefs.push_back({plies, i});
    }
    if (allRefs.empty()) return chosen;

    double bestScore = -1e18;
    for (int t = 0; t < 6; ++t) {
        const std::size_t picked = TsumeEditRandom::randBelow(rng, allRefs.size());
        const auto [plies, idx] = allRefs[picked];
        ++rngDraws;
        const Node& cand = m_layers.at(plies).at(idx);
        const double effective = effectiveScore(cand, false);
        if (effective > bestScore) {
            bestScore = effective;
            chosen = Selection{plies, idx};
        }
    }
    return chosen;
}

RetrogradeFrontier::Node RetrogradeFrontier::recordExpansion(
    const Selection& sel, const std::function<double(int)>& layerPenalty)
{
    auto it = m_layers.find(sel.layerPlies);
    if (it == m_layers.end() || sel.index < 0 || sel.index >= it->second.size()) return {};

    auto& layer = it->second;
    Node& target = layer[sel.index];
    ++target.expansions;
    target.score = target.baseScore - layerPenalty(target.expansions);
    const Node snapshot = target;

    // 展開ペナルティでスコアが下がる（または変化する）ため、即座に降順ソート不変条件を回復する
    qsizetype pos = sel.index;
    while (pos + 1 < layer.size() && layer[pos].score < layer[pos + 1].score) {
        std::swap(layer[pos], layer[pos + 1]);
        ++pos;
    }
    while (pos > 0 && layer[pos].score > layer[pos - 1].score) {
        std::swap(layer[pos], layer[pos - 1]);
        --pos;
    }
    return snapshot;
}

void RetrogradeFrontier::removeBySfen(int layerPlies, const QString& sfen)
{
    auto it = m_layers.find(layerPlies);
    if (it == m_layers.end()) return;
    auto& list = it->second;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&sfen](const Node& n) { return n.sfen == sfen; }),
               list.end());
    if (list.isEmpty()) m_layers.erase(it);
}
