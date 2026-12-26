/// @file tsumeretrogradebeamserializer.cpp
/// @brief TsumeRetrogradeBeam のチェックポイント JSON 書き出し・復元シリアライザの実装

#include "tsumeretrogradebeamserializer.h"

#include "tsumeexonsplicer.h"
#include "tsumelinemetrics.h"
#include "tsumepositionops.h"
#include "usimove.h"

#include <QJsonArray>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>

namespace {
constexpr std::size_t kMaxSavedEvalItems = 256;
constexpr std::size_t kMaxSavedVisitedHashes = 50000;
constexpr std::size_t kMaxRestoredFrontierItems = 4096;
constexpr std::size_t kMaxRestoredRepairItems = 256;
constexpr std::size_t kMaxRestoredPendingCertify = 4096;
constexpr std::size_t kMaxRestoredFoundPositions = 10000;
constexpr std::size_t kMaxRestoredCertifiedSeen = 100000;
constexpr double kMaxRestoredScore = 1e6;
/// 途中保存から戻す回数・時間の上限（足していってもあふれないよう、型の上限より十分小さくする）
constexpr int kMaxRestoredCount = 1000000000;
constexpr qint64 kMaxRestoredInt64 = 1000000000000000LL;
/// 余詰の修復を試した回数の上限（優先度の「手数×10 − 回数×15」があふれないように）
constexpr int kMaxRepairAttempts = 1000000;

double readFiniteScore(const QJsonObject& obj, const QString& key, double fallback = 0.0)
{
    const double value = obj.value(key).toDouble(fallback);
    if (!std::isfinite(value)) return fallback;
    return std::clamp(value, -kMaxRestoredScore, kMaxRestoredScore);
}

qint64 readInt64(const QJsonObject& obj, const QString& key)
{
    const QJsonValue val = obj.value(key);
    if (val.isString()) {
        bool ok = false;
        const qint64 parsed = val.toString().toLongLong(&ok);
        return ok ? std::clamp<qint64>(parsed, 0, kMaxRestoredInt64) : 0;
    }
    // 範囲外の小数を整数へ変換すると未定義動作なので、変換の前に範囲に収める
    const double value = val.toDouble();
    if (!(value > 0.0)) return 0;
    return value >= static_cast<double>(kMaxRestoredInt64) ? kMaxRestoredInt64 : static_cast<qint64>(value);
}

int readCount(const QJsonObject& obj, const QString& key, int defaultValue = 0)
{
    return std::clamp(obj.value(key).toInt(defaultValue), 0, kMaxRestoredCount);
}

/// 途中保存の文字列から乱数の状態を戻す。戻せないか使えない状態なら false（rng は変えない）
bool restoreRngState(const QString& text, std::mt19937_64& rng)
{
    constexpr qsizetype kMaxRngStateChars = 16384;
    if (text.isEmpty() || text.size() > kMaxRngStateChars) return false;
    std::istringstream stream(text.toStdString());
    std::mt19937_64 restored = rng;
    if (!(stream >> restored)) return false;
    std::mt19937_64 probe = restored;
    probe.discard(2 * std::mt19937_64::state_size);
    for (std::size_t i = 0; i < std::mt19937_64::state_size; ++i) {
        if (probe() != 0) {
            rng = restored;
            return true;
        }
    }
    return false;
}

QJsonObject evalItemJson(const TsumeRetrogradeBeam::EvalItem& item)
{
    QJsonObject eo;
    eo[QStringLiteral("sfen")] = item.sfen;
    eo[QStringLiteral("tag")] = item.tag;
    eo[QStringLiteral("min_plies")] = item.minDesiredPlies;
    eo[QStringLiteral("from_repair")] = item.fromRepair;
    return eo;
}

QJsonObject nodeJson(const TsumeRetrogradeBeam::Node& node)
{
    QJsonObject n;
    n[QStringLiteral("sfen")] = node.sfen;
    n[QStringLiteral("pv")] = QJsonArray::fromStringList(node.pv);
    n[QStringLiteral("plies")] = node.plies;
    n[QStringLiteral("surplus")] = node.surplusCount;
    n[QStringLiteral("base_score")] = node.baseScore;
    n[QStringLiteral("score")] = node.score;
    n[QStringLiteral("expansions")] = node.expansions;
    n[QStringLiteral("first_unique")] = node.firstMoveUnique;
    n[QStringLiteral("sig")] = node.signature;
    if (node.cvBin >= 0) n[QStringLiteral("cv_bin")] = node.cvBin;
    return n;
}

TsumeRetrogradeBeam::Node nodeFromJson(const QJsonObject& o, int cvBinCount)
{
    TsumeRetrogradeBeam::Node node;
    node.sfen = o.value(QStringLiteral("sfen")).toString();
    constexpr qsizetype kMaxRestoredPvMoves = 512;
    const QJsonArray pvArr = o.value(QStringLiteral("pv")).toArray();
    const qsizetype pvCount = std::min<qsizetype>(pvArr.size(), kMaxRestoredPvMoves);
    for (qsizetype i = 0; i < pvCount; ++i) node.pv.append(pvArr.at(i).toString());
    node.plies = o.value(QStringLiteral("plies")).toInt();
    node.surplusCount = readCount(o, QStringLiteral("surplus"));
    node.score = readFiniteScore(o, QStringLiteral("score"));
    node.expansions = readCount(o, QStringLiteral("expansions"));
    node.baseScore = o.contains(QStringLiteral("base_score"))
        ? readFiniteScore(o, QStringLiteral("base_score"), node.score)
        : std::clamp(node.score + TsumeLineMetrics::expansionPenalty(node.expansions),
                     -kMaxRestoredScore, kMaxRestoredScore);
    node.firstMoveUnique = o.value(QStringLiteral("first_unique")).toBool();
    node.signature = o.value(QStringLiteral("sig")).toString();
    if (o.contains(QStringLiteral("cv_bin"))) {
        const int bin = o.value(QStringLiteral("cv_bin")).toInt(-1);
        if (bin >= 0 && bin < cvBinCount) node.cvBin = bin;
    }
    return node;
}

QJsonObject repairItemJson(const TsumeRetrogradeBeam::RepairItem& item)
{
    QJsonObject r;
    r[QStringLiteral("sfen")] = item.sfen;
    if (!item.cook.path.isEmpty()) r[QStringLiteral("path")] = QJsonArray::fromStringList(item.cook.path);
    r[QStringLiteral("main_move")] = item.cook.mainMove;
    r[QStringLiteral("cook_move")] = item.cook.cookMove;
    r[QStringLiteral("plies")] = item.plies;
    r[QStringLiteral("attempts")] = item.attempts;
    return r;
}

QJsonObject pendingCertifyJson(const TsumeRetrogradeBeam::PendingCertifyItem& item)
{
    QJsonObject obj;
    obj[QStringLiteral("sfen")] = item.sfen;
    obj[QStringLiteral("allow_trim")] = item.allowTrimOnReject;
    return obj;
}

QJsonObject foundPositionJson(const TsumeRetrogradeBeam::FoundPosition& fp)
{
    QJsonObject fo;
    fo[QStringLiteral("sfen")] = fp.sfen;
    fo[QStringLiteral("pv")] = QJsonArray::fromStringList(fp.pv);
    fo[QStringLiteral("removed_pieces")] = fp.removedPieces;
    fo[QStringLiteral("verify_queries")] = fp.verifyQueries;
    fo[QStringLiteral("verify_ms")] = QString::number(fp.verifyMs);
    return fo;
}

TsumeRetrogradeBeam::FoundPosition foundPositionFromJson(const QJsonObject& o)
{
    TsumeRetrogradeBeam::FoundPosition fp;
    fp.sfen = o.value(QStringLiteral("sfen")).toString();
    constexpr qsizetype kMaxRestoredPvMoves = 512;
    const QJsonArray pvArr = o.value(QStringLiteral("pv")).toArray();
    const qsizetype pvCount = std::min<qsizetype>(pvArr.size(), kMaxRestoredPvMoves);
    for (qsizetype i = 0; i < pvCount; ++i) fp.pv.append(pvArr.at(i).toString());
    fp.removedPieces = readCount(o, QStringLiteral("removed_pieces"));
    fp.verifyQueries = readCount(o, QStringLiteral("verify_queries"));
    fp.verifyMs = readInt64(o, QStringLiteral("verify_ms"));
    return fp;
}

QJsonObject statsJson(const TsumeRetrogradeBeam::Stats& stats, qint64 elapsedMs)
{
    QJsonObject st;
    st[QStringLiteral("elapsed_ms")] = QString::number(elapsedMs);
    st[QStringLiteral("max_plies_reached")] = stats.maxPliesReached;
    st[QStringLiteral("generated_candidates")] = QString::number(stats.generatedCandidates);
    st[QStringLiteral("engine_queries")] = QString::number(stats.engineQueries);
    st[QStringLiteral("certified_rejected")] = stats.certifiedRejected;
    st[QStringLiteral("certified_inconclusive")] = stats.certifiedInconclusive;
    st[QStringLiteral("repair_succeeded")] = stats.repairSucceeded;
    st[QStringLiteral("learned_mutations")] = stats.learnedMutations;
    st[QStringLiteral("frequent_repairs")] = stats.frequentRepairs;
    st[QStringLiteral("engine_restarts")] = stats.engineRestarts;
    st[QStringLiteral("batches_since_progress")] = stats.batchesSinceProgress;
    return st;
}

TsumeRetrogradeBeam::Stats statsFromJson(const QJsonObject& st)
{
    TsumeRetrogradeBeam::Stats stats;
    stats.accumulatedElapsedMs = readInt64(st, QStringLiteral("elapsed_ms"));
    stats.maxPliesReached = readCount(st, QStringLiteral("max_plies_reached"));
    stats.generatedCandidates = readInt64(st, QStringLiteral("generated_candidates"));
    stats.engineQueries = readInt64(st, QStringLiteral("engine_queries"));
    stats.certifiedRejected = readCount(st, QStringLiteral("certified_rejected"));
    stats.certifiedInconclusive = readCount(st, QStringLiteral("certified_inconclusive"));
    stats.repairSucceeded = readCount(st, QStringLiteral("repair_succeeded"));
    stats.learnedMutations = readCount(st, QStringLiteral("learned_mutations"));
    stats.frequentRepairs = readCount(st, QStringLiteral("frequent_repairs"));
    stats.engineRestarts = readCount(st, QStringLiteral("engine_restarts"));
    stats.batchesSinceProgress = readCount(st, QStringLiteral("batches_since_progress"));
    return stats;
}

} // namespace

void TsumeRetrogradeBeamSerializer::writeJson(const TsumeRetrogradeBeam& beam, QJsonObject& root, qint64 elapsedMs,
                                              const std::optional<TsumeRetrogradeBeam::EvalItem>& inFlight)
{
    QJsonObject rngObj;
    rngObj[QStringLiteral("seed")] = QString::number(beam.rngSeedUsed());
    rngObj[QStringLiteral("draws")] = QString::number(beam.rngDraws());
    std::ostringstream rngStream;
    rngStream << beam.rng();
    rngObj[QStringLiteral("state")] = QString::fromStdString(rngStream.str());
    root[QStringLiteral("rng")] = rngObj;
    root[QStringLiteral("stats")] = statsJson(beam.stats(), elapsedMs);

    QJsonArray frontierArr;
    for (const auto& [plies, list] : beam.frontier().layers()) {
        for (const TsumeRetrogradeBeam::Node& node : list) frontierArr.append(nodeJson(node));
    }
    root[QStringLiteral("frontier")] = frontierArr;

    QJsonArray repairArr;
    for (const TsumeRetrogradeBeam::RepairItem& item : beam.repairQueue()) repairArr.append(repairItemJson(item));
    root[QStringLiteral("repair_queue")] = repairArr;

    QJsonArray pendingArr;
    for (const TsumeRetrogradeBeam::PendingCertifyItem& item : beam.pendingCertifyQueue()) {
        pendingArr.append(pendingCertifyJson(item));
    }
    root[QStringLiteral("pending_certify")] = pendingArr;

    QJsonArray evalArr;
    if (inFlight) evalArr.append(evalItemJson(*inFlight));
    const auto& evalQueue = beam.evalQueue();
    const std::size_t evalCap = std::min<std::size_t>(evalQueue.size(), kMaxSavedEvalItems);
    for (std::size_t i = 0; i < evalCap; ++i) evalArr.append(evalItemJson(evalQueue[i]));
    root[QStringLiteral("eval_queue")] = evalArr;

    QJsonArray foundArr;
    for (const TsumeRetrogradeBeam::FoundPosition& fp : beam.foundPositions()) {
        foundArr.append(foundPositionJson(fp));
    }
    root[QStringLiteral("found_positions")] = foundArr;

    QJsonArray certDoneArr;
    for (const QString& sfen : beam.certifiedQueuedOrDone()) certDoneArr.append(sfen);
    root[QStringLiteral("certified_seen")] = certDoneArr;

    QJsonArray visitedArr;
    const auto& visitedOrder = beam.visitedSet().order();
    const std::size_t visitKeep = std::min<std::size_t>(visitedOrder.size(), kMaxSavedVisitedHashes);
    const std::size_t startIdx = visitedOrder.size() - visitKeep;
    for (std::size_t i = startIdx; i < visitedOrder.size(); ++i) {
        visitedArr.append(QString::number(visitedOrder[i], 16));
    }
    root[QStringLiteral("visited_hashes")] = visitedArr;

    const auto& cvBias = beam.cvBiasMap();
    if (!cvBias.empty()) {
        QJsonObject cvObj;
        for (const auto& [bin, val] : cvBias) {
            cvObj[QString::number(bin)] = val;
        }
        root[QStringLiteral("cv_bias")] = cvObj;
    }
    if (beam.portfolio().totalExpansions() > 0) {
        root[QStringLiteral("portfolio_state")] = beam.portfolio().toJson();
    }
}

void TsumeRetrogradeBeamSerializer::readFrontierFromJson(const QJsonObject& root, int maxPlies,
                                                         QList<TsumeRetrogradeBeam::Node>& out)
{
    const auto isMove = [](const QString& text) { return UsiMove::parse(text).has_value(); };
    std::size_t restoredFrontier = 0;
    const QJsonArray frontier = root.value(QStringLiteral("frontier")).toArray();
    for (const auto& item : frontier) {
        if (restoredFrontier >= kMaxRestoredFrontierItems) break;
        ++restoredFrontier;
        TsumeRetrogradeBeam::Node node = nodeFromJson(item.toObject(), TsumeRetrogradeBeam::kCvBinCount);
        node.sfen = TsumePositionOps::canonicalProblemSfen(node.sfen);
        if (node.sfen.isEmpty() || node.plies < 1 || node.plies > maxPlies || node.pv.size() != node.plies
            || !std::all_of(node.pv.cbegin(), node.pv.cend(), isMove)) {
            continue;
        }
        if (const auto metrics = TsumeLineMetrics::analyzeLine(node.sfen, node.pv)) {
            node.attackPieces = metrics->attackPieces;
            node.defendBoardPieces = metrics->defendBoardPieces;
            node.initialKingFile = metrics->initialKingFile;
            node.initialKingRank = metrics->initialKingRank;
            node.sacrificeRatio = metrics->sacrificeRatio;
            node.pieceEfficiency = metrics->pieceEfficiency;
            if (node.cvBin < 0) node.cvBin = TsumeLineMetrics::collectiveVariableBin(*metrics);
            node.signature = TsumeLineMetrics::structuralSignature(
                metrics->initialKingFile, metrics->initialKingRank, node.pv);
            node.lineage = metrics->terminalKingSq >= 0
                ? TsumeExonSplicer::lineageKeyTail8FromKing(metrics->terminalKingSq, node.pv)
                : TsumeExonSplicer::lineageKeyTail8(node.sfen, node.pv);
        } else {
            node.signature = TsumeLineMetrics::structuralSignature(node.sfen, node.pv);
            node.lineage = TsumeExonSplicer::lineageKeyTail8(node.sfen, node.pv);
        }
        out.append(std::move(node));
    }
}

void TsumeRetrogradeBeamSerializer::readQueuesFromJson(const QJsonObject& root, int maxPlies,
                                                       TsumeRetrogradeBeam::RestoredState& out)
{
    const auto isMove = [](const QString& text) { return UsiMove::parse(text).has_value(); };
    const QJsonArray repairQueue = root.value(QStringLiteral("repair_queue")).toArray();
    for (const auto& item : repairQueue) {
        if (out.repairQueue.size() >= kMaxRestoredRepairItems) break;
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(o.value(QStringLiteral("sfen")).toString());
        const QString mainMove = o.value(QStringLiteral("main_move")).toString();
        const QString cook = o.value(QStringLiteral("cook_move")).toString();
        if (sfen.isEmpty() || !isMove(cook) || (!mainMove.isEmpty() && !isMove(mainMove))) continue;
        QStringList path;
        const QJsonArray pathArray = o.value(QStringLiteral("path")).toArray();
        bool pathOk = pathArray.size() % 2 == 0 && pathArray.size() < maxPlies;
        for (qsizetype i = 0; pathOk && i < pathArray.size(); ++i) {
            path.append(pathArray.at(i).toString());
            pathOk = isMove(path.last());
        }
        if (!pathOk) continue;
        out.repairQueue.push_back(TsumeRetrogradeBeam::RepairItem{
            sfen, TsumeEditBoard::Cook{path, mainMove, cook},
            std::clamp(o.value(QStringLiteral("plies")).toInt(), 0, maxPlies),
            std::clamp(o.value(QStringLiteral("attempts")).toInt(), 0, kMaxRepairAttempts)});
    }
    const QJsonArray pendingCertify = root.value(QStringLiteral("pending_certify")).toArray();
    for (const auto& item : pendingCertify) {
        if (out.pendingCertify.size() >= kMaxRestoredPendingCertify) break;
        const bool isObject = item.isObject();
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(
            isObject ? o.value(QStringLiteral("sfen")).toString() : item.toString());
        if (!sfen.isEmpty()) {
            out.pendingCertify.push_back(TsumeRetrogradeBeam::PendingCertifyItem{
                sfen, isObject && o.value(QStringLiteral("allow_trim")).toBool(true)});
        }
    }
    const QJsonArray evalQueue = root.value(QStringLiteral("eval_queue")).toArray();
    for (const auto& item : evalQueue) {
        if (out.evalQueue.size() >= kMaxSavedEvalItems) break;
        const QJsonObject o = item.toObject();
        const QString sfen = TsumePositionOps::canonicalProblemSfen(o.value(QStringLiteral("sfen")).toString());
        if (sfen.isEmpty()) continue;
        out.evalQueue.push_back(TsumeRetrogradeBeam::EvalItem{
            sfen, o.value(QStringLiteral("tag")).toString(),
            std::clamp(o.value(QStringLiteral("min_plies")).toInt(1), 1, maxPlies),
            o.value(QStringLiteral("from_repair")).toBool()});
    }
}

void TsumeRetrogradeBeamSerializer::readJson(TsumeRetrogradeBeam& beam, const QJsonObject& root)
{
    TsumeRetrogradeBeam::RestoredState state;
    const QJsonObject rngObj = root.value(QStringLiteral("rng")).toObject();
    bool seedOk = false;
    state.rngSeedUsed = rngObj.value(QStringLiteral("seed")).toString().toULongLong(&seedOk);
    if (!seedOk || state.rngSeedUsed == 0) {
        state.rngSeedUsed = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    }
    state.rngDraws = readInt64(rngObj, QStringLiteral("draws"));
    state.rng = beam.rng();
    if (!restoreRngState(rngObj.value(QStringLiteral("state")).toString(), state.rng)) {
        state.rng.seed(state.rngSeedUsed ^ (static_cast<std::uint64_t>(state.rngDraws) * 0x9e3779b97f4a7c15ULL));
    }

    state.stats = statsFromJson(root.value(QStringLiteral("stats")).toObject());

    if (root.contains(QStringLiteral("portfolio_state"))) {
        state.portfolioState = root.value(QStringLiteral("portfolio_state")).toObject();
    }

    // 途中保存は人から受け取ることもあるので、ファイルの中身を確かめてから戻す
    const int targetMoves = beam.config().targetMoves;
    const int maxPlies = std::max(1, targetMoves);
    readFrontierFromJson(root, maxPlies, state.frontierNodes);
    readQueuesFromJson(root, maxPlies, state);

    // 採択した局面は、結果の一覧・出力ファイルに出るので、目標手数の正しい詰み手順のものだけを戻す
    const QJsonArray foundPositions = root.value(QStringLiteral("found_positions")).toArray();
    for (const auto& item : foundPositions) {
        if (static_cast<std::size_t>(state.foundPositions.size()) >= kMaxRestoredFoundPositions) break;
        TsumeRetrogradeBeam::FoundPosition fp = foundPositionFromJson(item.toObject());
        fp.sfen = TsumePositionOps::canonicalProblemSfen(fp.sfen);
        if (fp.sfen.isEmpty() || fp.pv.size() != targetMoves
            || !TsumePositionOps::validateMateLine(fp.sfen, fp.pv).valid) {
            continue;
        }
        state.foundPositions.append(std::move(fp));
    }
    const QJsonArray certifiedSeen = root.value(QStringLiteral("certified_seen")).toArray();
    for (const auto& item : certifiedSeen) {
        if (static_cast<std::size_t>(state.certifiedSeen.size()) >= kMaxRestoredCertifiedSeen) break;
        const QString sfen = TsumePositionOps::canonicalProblemSfen(item.toString());
        if (!sfen.isEmpty()) state.certifiedSeen.append(sfen);
    }
    const QJsonArray visitedHashes = root.value(QStringLiteral("visited_hashes")).toArray();
    for (const auto& item : visitedHashes) {
        if (static_cast<std::size_t>(state.visitedHashes.size()) >= kMaxSavedVisitedHashes) break;
        bool ok = false;
        const std::uint64_t h = item.toString().toULongLong(&ok, 16);
        if (ok) state.visitedHashes.append(h);
    }
    const QJsonObject cvObj = root.value(QStringLiteral("cv_bias")).toObject();
    for (auto it = cvObj.constBegin(); it != cvObj.constEnd(); ++it) {
        bool ok = false;
        const int bin = it.key().toInt(&ok);
        const double val = it.value().toDouble(0.0);
        if (ok && bin >= 0 && bin < TsumeRetrogradeBeam::kCvBinCount && std::isfinite(val) && val > 0.0) {
            state.cvBias[bin] = std::clamp(val, 0.0, TsumeRetrogradeBeam::kCvMaxBias);
        }
    }

    beam.restoreFromSnapshot(std::move(state));
}
