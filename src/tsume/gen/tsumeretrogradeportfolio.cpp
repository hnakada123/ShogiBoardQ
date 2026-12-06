/// @file tsumeretrogradeportfolio.cpp
/// @brief 共分散ポートフォリオ・リアルオプション時間価値・空間ピグー混雑課金の実装

#include "tsumeretrogradeportfolio.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace {
constexpr double kRbfGamma = 4.0;
constexpr double kCovarianceWeight = 42.0;
constexpr double kRealOptionWeight = 30.0;
constexpr double kPigouTaxWeight = 55.0;
constexpr double kPigouFreeShareThreshold = 0.14;
constexpr double kUnderdevelopedFileSubsidy = 12.0;
constexpr int kMinExpansionsForPigou = 5;
constexpr int kMaxTrackedLineages = 512;
constexpr int kMaxRestoredCount = 1000000000;
} // namespace

TsumeRetrogradePortfolio::SpatialFeature TsumeRetrogradePortfolio::SpatialFeature::make(
    int kingFile, int kingRank, int attackPieces, int defendBoardPieces,
    double sacrificeRatio, double pieceEfficiency)
{
    SpatialFeature f;
    const double kf = (kingFile >= 1 && kingFile <= 9) ? static_cast<double>(kingFile) : 5.0;
    const double kr = (kingRank >= 1 && kingRank <= 9) ? static_cast<double>(kingRank) : 4.0;
    f.values[0] = kf / 9.0;
    f.values[1] = kr / 9.0;
    f.values[2] = std::clamp(static_cast<double>(attackPieces) / 20.0, 0.0, 1.5);
    f.values[3] = std::clamp(static_cast<double>(defendBoardPieces) / 16.0, 0.0, 1.5);
    f.values[4] = std::clamp(sacrificeRatio, 0.0, 1.0);
    f.values[5] = std::clamp(pieceEfficiency / 6.0, 0.0, 1.0);
    return f;
}

double TsumeRetrogradePortfolio::SpatialFeature::correlationWith(const SpatialFeature& other) const
{
    double distSq = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double d = values[i] - other.values[i];
        distSq += d * d;
    }
    return std::exp(-kRbfGamma * distSq);
}

void TsumeRetrogradePortfolio::clear()
{
    m_fileExpansions.fill(0);
    m_totalExpansions = 0;
    m_lineageExpansions.clear();
    m_lineageCentroids.clear();
}

void TsumeRetrogradePortfolio::registerLineageFeature(const QString& lineage, const SpatialFeature& feature)
{
    if (lineage.isEmpty()) return;
    const auto it = m_lineageCentroids.find(lineage);
    if (it == m_lineageCentroids.end()) {
        if (static_cast<int>(m_lineageCentroids.size()) >= kMaxTrackedLineages) return;
        m_lineageCentroids.emplace(lineage, feature);
        return;
    }
    for (std::size_t i = 0; i < feature.values.size(); ++i) {
        it->second.values[i] = 0.7 * it->second.values[i] + 0.3 * feature.values[i];
    }
}

void TsumeRetrogradePortfolio::recordExpansion(const QString& lineage, int kingFile)
{
    ++m_totalExpansions;
    if (kingFile >= 1 && kingFile <= 9) {
        ++m_fileExpansions[static_cast<std::size_t>(kingFile)];
    }
    if (!lineage.isEmpty()) {
        if (m_lineageExpansions.find(lineage) != m_lineageExpansions.end()
            || static_cast<int>(m_lineageExpansions.size()) < kMaxTrackedLineages) {
            ++m_lineageExpansions[lineage];
        }
    }
}

double TsumeRetrogradePortfolio::covarianceRisk(const QString& lineage, const SpatialFeature& feature) const
{
    if (m_lineageExpansions.empty()) return 0.0;
    double totalWeight = 0.0;
    for (const auto& [lin, count] : m_lineageExpansions) {
        Q_UNUSED(lin)
        totalWeight += static_cast<double>(count);
    }
    if (totalWeight <= 0.0) return 0.0;

    double risk = 0.0;
    for (const auto& [lin, count] : m_lineageExpansions) {
        const double w = static_cast<double>(count) / totalWeight;
        if (!lineage.isEmpty() && lin == lineage) {
            risk += w;
        } else {
            const auto cit = m_lineageCentroids.find(lin);
            const double corr = (cit != m_lineageCentroids.end()) ? feature.correlationWith(cit->second) : 0.0;
            risk += w * corr;
        }
    }
    return risk;
}

double TsumeRetrogradePortfolio::realOptionValue(const Query& query)
{
    if (query.maxAttackPieces <= 0 || query.targetMoves <= 1) return 0.0;
    const double atkSlack =
        static_cast<double>(std::max(0, query.maxAttackPieces - query.attackPieces))
        / static_cast<double>(query.maxAttackPieces);
    const double freeBoard =
        static_cast<double>(std::max(0, 81 - query.attackPieces - query.defendBoardPieces - 1)) / 81.0;
    const double remainRatio =
        static_cast<double>(std::max(1, query.targetMoves - query.plies))
        / static_cast<double>(std::max(2, query.targetMoves));
    const double eff = std::clamp(query.pieceEfficiency, 0.0, 5.0);
    return kRealOptionWeight * atkSlack * freeBoard * std::sqrt(remainRatio) * eff;
}

double TsumeRetrogradePortfolio::spatialPigouAdjustment(int kingFile) const
{
    if (m_totalExpansions < kMinExpansionsForPigou || kingFile < 1 || kingFile > 9) return 0.0;
    const double share = static_cast<double>(m_fileExpansions[static_cast<std::size_t>(kingFile)])
        / static_cast<double>(m_totalExpansions);
    double adj = -kPigouTaxWeight * std::max(0.0, share - kPigouFreeShareThreshold);
    if (kingFile >= 4) adj += kUnderdevelopedFileSubsidy;
    return adj;
}

double TsumeRetrogradePortfolio::scoreAdjustment(const Query& query) const
{
    const double covPenalty = kCovarianceWeight * covarianceRisk(query.lineage, query.feature);
    const double optValue = realOptionValue(query);
    const double pigou = spatialPigouAdjustment(query.kingFile);
    return optValue + pigou - covPenalty;
}

QJsonObject TsumeRetrogradePortfolio::toJson() const
{
    QJsonObject obj;
    obj[QStringLiteral("total_expansions")] = m_totalExpansions;
    QJsonArray filesArr;
    for (int f = 1; f <= 9; ++f) {
        filesArr.append(m_fileExpansions[static_cast<std::size_t>(f)]);
    }
    obj[QStringLiteral("file_expansions")] = filesArr;
    QJsonObject linObj;
    for (const auto& [lin, cnt] : m_lineageExpansions) {
        linObj[lin] = cnt;
    }
    obj[QStringLiteral("lineage_expansions")] = linObj;
    QJsonObject centObj;
    for (const auto& [lin, feat] : m_lineageCentroids) {
        QJsonArray arr;
        for (const double v : feat.values) arr.append(v);
        centObj[lin] = arr;
    }
    obj[QStringLiteral("lineage_centroids")] = centObj;
    return obj;
}

void TsumeRetrogradePortfolio::loadJson(const QJsonObject& obj)
{
    clear();
    if (obj.isEmpty()) return;
    m_totalExpansions = std::clamp(obj.value(QStringLiteral("total_expansions")).toInt(), 0, kMaxRestoredCount);
    const QJsonArray filesArr = obj.value(QStringLiteral("file_expansions")).toArray();
    for (int f = 1; f <= 9 && f - 1 < filesArr.size(); ++f) {
        m_fileExpansions[static_cast<std::size_t>(f)] = std::clamp(filesArr.at(f - 1).toInt(), 0, kMaxRestoredCount);
    }
    const QJsonObject linObj = obj.value(QStringLiteral("lineage_expansions")).toObject();
    for (auto it = linObj.constBegin(); it != linObj.constEnd(); ++it) {
        if (static_cast<int>(m_lineageExpansions.size()) >= kMaxTrackedLineages) break;
        const int cnt = std::clamp(it.value().toInt(), 0, kMaxRestoredCount);
        if (cnt > 0) m_lineageExpansions[it.key()] = cnt;
    }
    const QJsonObject centObj = obj.value(QStringLiteral("lineage_centroids")).toObject();
    for (auto it = centObj.constBegin(); it != centObj.constEnd(); ++it) {
        if (static_cast<int>(m_lineageCentroids.size()) >= kMaxTrackedLineages) break;
        const QJsonArray arr = it.value().toArray();
        if (arr.size() != 6) continue;
        SpatialFeature feat;
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            const double v = arr.at(i).toDouble(0.0);
            if (!std::isfinite(v)) {
                ok = false;
                break;
            }
            feat.values[static_cast<std::size_t>(i)] = std::clamp(v, 0.0, 2.0);
        }
        if (ok) m_lineageCentroids[it.key()] = feat;
    }
}
