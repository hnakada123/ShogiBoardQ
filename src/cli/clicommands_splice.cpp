/// @file clicommands_splice.cpp
/// @brief shogiboardq-cli の splice-tsume コマンド（De Bruijn エクソン接合・反復連鎖・内蔵厳密検証）

#include "clicommands.h"

#include "clioutput.h"
#include "clistopwatcher.h"
#include "inputpath.h"
#include "outputpath.h"
#include "tsumecollectionwriter.h"
#include "tsumeexonsplicer.h"
#include "tsumegeneratorlimits.h"
#include "tsumeimmunefilter.h"
#include "tsumelinemetrics.h"
#include "tsumepositionops.h"
#include "tsumeproofnumbersearch.h"
#include "tsumeretrogradegenerator.h"
#include "tsumeretrogradeops.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <random>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr qint64 kProgressIntervalMs = 1000;

/// 入力ファイルの行を lines へ追加する（指定が空なら何もしない）
std::optional<int> appendSpliceInputLines(const QString& path, const QString& paramName, QStringList& lines)
{
    if (path.isEmpty()) return std::nullopt;
    if (const auto failure = InputPath::check(path)) {
        return CliOutput::failEvent(failure->kind, failure->message);
    }
    QString fileError;
    const auto read = TsumeRetrogradeGenerator::readInputLines(path, &fileError);
    if (!read) {
        return CliOutput::failEvent(ErrorKind::InvalidContent,
                                    QStringLiteral("Cannot open %1: %2").arg(paramName, fileError));
    }
    lines.append(*read);
    return std::nullopt;
}

int countAttackPieces(const shogi::Position& pos)
{
    int total = 0;
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        if (pos.piece_at(sq) > 0) ++total;
    }
    for (int k = 1; k <= 7; ++k) {
        total += pos.hand_count(shogi::Color::Black, static_cast<shogi::PieceType>(k));
    }
    return total;
}

int countAttackPiecesSfen(const QString& sfen)
{
    shogi::Position pos;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, pos)) return 0;
    return countAttackPieces(pos);
}

bool passesEfficiencyFilter(const QString& line, int minEffX10, int* pliesOut = nullptr, int* atkOut = nullptr)
{
    const qsizetype movesIdx = line.indexOf(QLatin1String(" moves "));
    if (movesIdx < 0) return false;
    const QString sfenPart = line.left(movesIdx).trimmed();
    const int plies = static_cast<int>(
        line.mid(movesIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts).size());
    if (plies < 1 || plies % 2 == 0) return false;
    const int atk = countAttackPiecesSfen(sfenPart);
    if (atk <= 0) return false;
    if (pliesOut) *pliesOut = plies;
    if (atkOut) *atkOut = atk;
    if (minEffX10 <= 0) return true;
    return plies * 10 >= minEffX10 * atk;
}

/// prefix / infix / fba_2hop 候補を 2:1:1 のラウンドロビンで混成し、
/// max_per_suffix 上限や時間枠で新演算子（infix / fba_2hop）が枯渇しないようにする
QList<TsumeExonSplicer::SplicedCandidate> interleaveCandidates(
    const QList<TsumeExonSplicer::SplicedCandidate>& prefix,
    const QList<TsumeExonSplicer::SplicedCandidate>& infix,
    const QList<TsumeExonSplicer::SplicedCandidate>& fba)
{
    QList<TsumeExonSplicer::SplicedCandidate> merged;
    merged.reserve(prefix.size() + infix.size() + fba.size());
    qsizetype ip = 0;
    qsizetype ii = 0;
    qsizetype ifb = 0;
    while (ip < prefix.size() || ii < infix.size() || ifb < fba.size()) {
        for (int k = 0; k < 2 && ip < prefix.size(); ++k) merged.append(prefix.at(ip++));
        if (ii < infix.size()) merged.append(infix.at(ii++));
        if (ifb < fba.size()) merged.append(fba.at(ifb++));
    }
    return merged;
}

/// splice-tsume --verify 用の内蔵証明数探索ベース完全厳密検証器
class LocalStrictVerifier
{
public:
    struct Result {
        bool unique = false;
        bool skippedByImmune = false;
        int plies = 0;
        int attackPieces = 0;
        QString sfen;
        QStringList pv;
        QString learnedEpitope;
        int removedPieces = 0;
        int queries = 0;
    };

    LocalStrictVerifier(int timeoutMs, bool allowFinalAlt, bool requireNoSurplus, const std::atomic_bool& stop,
                        TsumeImmuneFilter::EpitopeLibrary* immuneLib = nullptr)
        : m_timeoutMs(timeoutMs)
        , m_allowFinalAlt(allowFinalAlt)
        , m_requireNoSurplus(requireNoSurplus)
        , m_stop(stop)
        , m_immuneLib(immuneLib)
    {
    }

    Result verifyAndTrim(const QString& startSfen, int targetMoves, int minTarget, int maxTarget)
    {
        Result out;
        shogi::Position cur;
        if (!TsumePositionOps::loadSingleKingProblem(startSfen, cur)) return out;
        if (cur.side_to_move() != shogi::Color::Black || cur.is_in_check(shogi::Color::White)) return out;

        const int searchCap = (targetMoves > 0) ? targetMoves : maxTarget;
        const auto lineRes = solveExactLine(cur, searchCap, out.queries);
        if (!lineRes) return out;
        const int plies = lineRes->first;
        if (targetMoves > 0) {
            if (plies != targetMoves) return out;
        } else if (plies < minTarget || plies > maxTarget) {
            return out;
        }

        int removed = 0;
        QStringList verifiedPv = lineRes->second;
        if (m_immuneLib) {
            const QString curSfen = TsumePositionOps::toSfenMoveOne(cur);
            const auto conf = TsumeImmuneFilter::detectSoundConfluence(curSfen, verifiedPv, true, m_allowFinalAlt);
            if ((conf.ply >= 0 && !conf.cookMove.isEmpty())
                || m_immuneLib->matchesLine(curSfen, verifiedPv, m_allowFinalAlt)) {
                out.skippedByImmune = true;
                return out;
            }
        }
        for (;;) {
            if (m_stop.load(std::memory_order_relaxed)) return Result{};
            QString learned;
            if (verifyMainLine(cur, plies, out.queries, &learned) != VerifyStatus::Unique) {
                Result rej;
                rej.queries = out.queries;
                rej.learnedEpitope = learned;
                return rej;
            }

            const auto trims = TsumePositionOps::onePieceRemoved(cur);
            int removableIdx = -1;
            for (std::size_t i = 0; i < trims.size(); ++i) {
                if (m_stop.load(std::memory_order_relaxed)) return Result{};
                if (trims[i].is_in_check(shogi::Color::White)) continue;
                const auto trimLine = solveExactLine(trims[i], plies, out.queries);
                if (!trimLine) {
                    if (m_lastStatus == TsumeProofNumberSearch::Status::Unknown
                        || m_lastStatus == TsumeProofNumberSearch::Status::Cancelled) {
                        return Result{};
                    }
                    continue;
                }
                if (trimLine->first != plies) continue;
                const VerifyStatus trimSt = verifyMainLine(trims[i], plies, out.queries);
                if (trimSt == VerifyStatus::Unknown) return Result{};
                if (trimSt == VerifyStatus::Unique) {
                    removableIdx = static_cast<int>(i);
                    verifiedPv = trimLine->second;
                    break;
                }
            }
            if (removableIdx < 0) break;
            cur = trims[static_cast<std::size_t>(removableIdx)];
            ++removed;
        }

        out.unique = true;
        out.plies = plies;
        out.attackPieces = countAttackPieces(cur);
        out.sfen = TsumePositionOps::toSfenMoveOne(cur);
        out.pv = verifiedPv;
        out.removedPieces = removed;
        return out;
    }

private:
    enum class VerifyStatus { Unique, Rejected, Unknown };

    static int attackerHandCount(const shogi::Position& pos)
    {
        int total = 0;
        for (int k = 1; k <= 7; ++k) {
            total += pos.hand_count(shogi::Color::Black, static_cast<shogi::PieceType>(k));
        }
        return total;
    }

    std::optional<std::pair<int, QStringList>> solveExactLine(const shogi::Position& pos, int maxPlies, int& queries)
    {
        ++queries;
        const auto res = m_solver.solveLine(pos, shogi::Color::Black, maxPlies, m_timeoutMs, m_stop);
        m_lastStatus = res.status;
        if (res.status != TsumeProofNumberSearch::Status::Mate || !res.exact
            || static_cast<int>(res.line.size()) != res.plies) {
            return std::nullopt;
        }
        shogi::Position cur = pos;
        QStringList pv;
        pv.reserve(static_cast<qsizetype>(res.line.size()));
        for (const shogi::Move& mv : res.line) {
            pv.append(QString::fromStdString(cur.move_to_usi(mv)));
            if (!cur.do_move(mv)) return std::nullopt;
        }
        return std::make_pair(res.plies, pv);
    }

    int cachedDistance(const shogi::Position& pos, std::unordered_map<std::string, int>& cache, int& queries)
    {
        const std::string key = pos.to_sfen_without_ply();
        const auto it = cache.find(key);
        if (it != cache.end()) return it->second;
        ++queries;
        const auto res = m_solver.solve(pos, shogi::Color::Black, TsumeProofNumberSearch::kNoPlyLimit,
                                        m_timeoutMs, m_stop);
        if (res.status == TsumeProofNumberSearch::Status::NoMate) {
            cache[key] = -1;
            return -1;
        }
        if (res.status == TsumeProofNumberSearch::Status::Mate && res.exact) {
            cache[key] = res.plies;
            return res.plies;
        }
        return -2;
    }

    VerifyStatus verifyMainLine(const shogi::Position& start, int totalPlies, int& queries,
                                QString* learnedEpitopeOut = nullptr)
    {
        std::unordered_map<std::string, int> distCache;
        distCache[start.to_sfen_without_ply()] = totalPlies;
        return verifyNode(start, totalPlies, distCache, queries, learnedEpitopeOut);
    }

    VerifyStatus verifyNode(const shogi::Position& pos, int remaining,
                            std::unordered_map<std::string, int>& distCache, int& queries,
                            QString* learnedEpitopeOut)
    {
        if (m_stop.load(std::memory_order_relaxed)) return VerifyStatus::Unknown;
        struct Reply { shogi::Position next; int dist; };
        struct Winner { int len; QString usi; shogi::Position checked; std::vector<Reply> replies; };

        bool undecided = false;
        std::vector<Winner> winners;

        for (const shogi::Move& mv : pos.generate_legal_moves()) {
            shogi::Position checked = pos;
            if (!checked.do_move(mv) || !checked.is_in_check(shogi::Color::White)) continue;

            Winner cand{1, QString::fromStdString(pos.move_to_usi(mv)), checked, {}};
            bool refuted = false;
            bool missing = false;
            auto defs = checked.generate_legal_moves();
            std::sort(defs.begin(), defs.end(), [&](const shogi::Move& a, const shogi::Move& b) {
                return TsumePositionOps::defenseRefutationPriority(checked, a)
                     < TsumePositionOps::defenseRefutationPriority(checked, b);
            });
            for (const shogi::Move& def : defs) {
                shogi::Position after = checked;
                if (!after.do_move(def)) continue;
                const int d = cachedDistance(after, distCache, queries);
                if (d == -1) { refuted = true; break; }
                if (d == -2) { missing = true; continue; }
                cand.len = std::max(cand.len, d + 2);
                cand.replies.push_back({std::move(after), d});
            }
            if (refuted) continue;
            if (missing) { undecided = true; continue; }

            if (cand.replies.empty() && m_requireNoSurplus && attackerHandCount(cand.checked) > 0) {
                return VerifyStatus::Rejected;
            }
            winners.push_back(std::move(cand));
            if (winners.size() > 1) {
                if (!(remaining == 1 && m_allowFinalAlt)) {
                    if (m_immuneLib && learnedEpitopeOut && learnedEpitopeOut->isEmpty()) {
                        *learnedEpitopeOut = m_immuneLib->learn(pos, winners.front().usi, winners.back().usi);
                    }
                    return VerifyStatus::Rejected;
                }
            }
        }
        if (undecided) return VerifyStatus::Unknown;
        if (winners.empty()) return VerifyStatus::Rejected;
        const Winner& mainWin = winners.front();
        if (mainWin.len != remaining) return VerifyStatus::Rejected;
        if (mainWin.replies.empty()) return VerifyStatus::Unique;

        for (const Reply& r : mainWin.replies) {
            if (r.dist + 2 != remaining) continue;
            const VerifyStatus st = verifyNode(r.next, remaining - 2, distCache, queries, learnedEpitopeOut);
            if (st != VerifyStatus::Unique) return st;
        }
        return VerifyStatus::Unique;
    }

    int m_timeoutMs = 1500;
    bool m_allowFinalAlt = false;
    bool m_requireNoSurplus = true;
    const std::atomic_bool& m_stop;
    TsumeImmuneFilter::EpitopeLibrary* m_immuneLib = nullptr;
    TsumeProofNumberSearch m_solver;
    TsumeProofNumberSearch::Status m_lastStatus = TsumeProofNumberSearch::Status::Unknown;
};

/// splice-tsume の停止要求・共有抗体受信を橋渡しする受信役
class SpliceStopBridge : public QObject
{
    Q_OBJECT
public:
    explicit SpliceStopBridge(std::atomic_bool* stopFlag, TsumeImmuneFilter::EpitopeLibrary* immuneLib = nullptr)
        : m_stopFlag(stopFlag)
        , m_immuneLib(immuneLib)
    {
    }

public slots:
    void onStopRequested()
    {
        if (m_stopFlag) m_stopFlag->store(true, std::memory_order_relaxed);
    }

    void onControlLine(const QString& line)
    {
        if (m_immuneLib && line.startsWith(QLatin1String("epitope "))) {
            m_immuneLib->addSerialized(line.mid(8).trimmed());
        }
    }

private:
    std::atomic_bool* m_stopFlag = nullptr;
    TsumeImmuneFilter::EpitopeLibrary* m_immuneLib = nullptr;
};

struct SuffixItem {
    QString line;
    int plies = 0;
    int attackPieces = 0;
    double priority = 0.0;
    std::uint64_t tie = 0;
};

struct SpliceSession {
    int targetMoves = 0;
    int minTarget = 15;
    int maxTarget = TsumeGeneratorLimits::kMaxTargetMoves;
    int minPrefix = 2;
    int maxPrefix = 20;
    int maxPositions = 100;
    int iterations = 1;
    int maxPerSuffix = 8;
    int minEffX10 = 0;
    bool verify = false;
    bool preferZeroLoss = false;
    bool mirrorDonors = true;
    bool enableInfix = true;
    bool enableFbaMultihop = true;
    bool enableImmuneFilter = true;
    bool excludeSimilar = true;
    bool addRemaining = true;
    TsumeExonSplicer::Options baseOpts;

    TsumeExonSplicer::ExonIndex index;
    TsumeImmuneFilter::EpitopeLibrary immuneLib;
    QSet<QString> seenSfens;
    QSet<QString> diversityKeys;
    TsumeCollectionWriter::Appender appender;
    std::mt19937_64 rng;
    QElapsedTimer timer;

    int generated = 0;
    int emitted = 0;
    int verifiedRejected = 0;
    int skippedSimilar = 0;
    int skippedImmune = 0;
    qint64 lastProgressMs = 0;
    bool ioFailed = false;
    int ioErrorCode = 0;

    void registerExisting(const QString& raw)
    {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) return;
        const qsizetype movesIdx = trimmed.indexOf(QLatin1String(" moves "));
        const QString sfenPart = movesIdx >= 0 ? trimmed.left(movesIdx).trimmed() : trimmed;
        const QString norm = TsumeRetrogradeOps::normalizeProblemSfen(sfenPart, addRemaining);
        if (!norm.isEmpty()) seenSfens.insert(norm);
        if (movesIdx >= 0 && excludeSimilar && !norm.isEmpty()) {
            const QStringList pv = trimmed.mid(movesIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (const QString& key : TsumeLineMetrics::diversityKeys(norm, pv)) {
                diversityKeys.insert(key);
            }
        }
    }

    std::vector<SuffixItem> buildOrderedSuffixes(const QStringList& lines, int round)
    {
        std::vector<SuffixItem> items;
        items.reserve(static_cast<std::size_t>(lines.size()));
        const int effFilter = (round == 1) ? minEffX10 : 0;
        for (const QString& line : lines) {
            int plies = 0;
            int atk = 0;
            if (!passesEfficiencyFilter(line, effFilter, &plies, &atk)) continue;
            const double eff = static_cast<double>(plies) / static_cast<double>(std::max(1, atk));
            const double prio = preferZeroLoss
                ? static_cast<double>(plies) + eff * 6.0
                : static_cast<double>(plies);
            items.push_back({line, plies, atk, prio, rng()});
        }
        std::sort(items.begin(), items.end(), [](const SuffixItem& a, const SuffixItem& b) {
            if (std::abs(a.priority - b.priority) > 1e-6) return a.priority > b.priority;
            return a.tie < b.tie;
        });
        return items;
    }

    void maybeEmitProgress()
    {
        if (timer.elapsed() - lastProgressMs < kProgressIntervalMs) return;
        lastProgressMs = timer.elapsed();
        QJsonObject prog;
        prog[QStringLiteral("generated")] = generated;
        prog[QStringLiteral("found")] = emitted;
        prog[QStringLiteral("rejected")] = verifiedRejected;
        prog[QStringLiteral("skipped_similar")] = skippedSimilar;
        prog[QStringLiteral("skipped_immune")] = skippedImmune;
        prog[QStringLiteral("immune_epitopes")] = immuneLib.size();
        prog[QStringLiteral("elapsed_ms")] = static_cast<double>(timer.elapsed());
        CliOutput::printEvent(QStringLiteral("progress"), prog);
    }

    bool emitUnverified(const TsumeExonSplicer::SplicedCandidate& cand, int round)
    {
        if (appender.isOpen()) {
            QString ioErr;
            if (!appender.append(cand.sfen, {}, false, &ioErr)) {
                ioFailed = true;
                ioErrorCode = CliOutput::failEvent(ErrorKind::FileError,
                                                   QStringLiteral("Failed to write output file: %1").arg(ioErr));
                return false;
            }
        }
        ++emitted;
        QJsonObject posObj;
        posObj[QStringLiteral("index")] = emitted;
        posObj[QStringLiteral("round")] = round;
        posObj[QStringLiteral("sfen")] = cand.sfen;
        posObj[QStringLiteral("expected_plies")] = cand.expectedPlies;
        posObj[QStringLiteral("prefix_plies")] = cand.prefixPlies;
        posObj[QStringLiteral("suffix_plies")] = cand.suffixPlies;
        posObj[QStringLiteral("net_attack_delta")] = cand.netAttackDelta;
        posObj[QStringLiteral("splice_mode")] = cand.spliceMode;
        posObj[QStringLiteral("hops")] = cand.hops;
        if (cand.infixCutPly > 0) posObj[QStringLiteral("infix_cut_ply")] = cand.infixCutPly;
        posObj[QStringLiteral("cross_lineage")] = cand.crossLineage;
        posObj[QStringLiteral("mirrored_donor")] = cand.mirroredDonor;
        posObj[QStringLiteral("expected_prefix")] = QJsonArray::fromStringList(cand.expectedPrefix);
        posObj[QStringLiteral("elapsed_ms")] = static_cast<double>(timer.elapsed());
        CliOutput::printEvent(QStringLiteral("position"), posObj);
        return true;
    }

    bool emitVerified(const LocalStrictVerifier::Result& vr, const TsumeExonSplicer::SplicedCandidate& cand,
                      int round, QStringList& roundNewLines, bool countAsFinal)
    {
        if (vr.sfen != cand.sfen && seenSfens.contains(vr.sfen)) {
            ++skippedSimilar;
            return false;
        }
        QStringList keys;
        if (excludeSimilar) {
            keys = TsumeLineMetrics::diversityKeys(vr.sfen, vr.pv);
            for (const QString& key : keys) {
                if (diversityKeys.contains(key)) {
                    ++skippedSimilar;
                    return false;
                }
            }
        }
        seenSfens.insert(vr.sfen);
        for (const QString& key : keys) diversityKeys.insert(key);

        const QString fullLine = vr.sfen + QStringLiteral(" moves ") + vr.pv.join(QLatin1Char(' '));
        roundNewLines.append(fullLine);
        index.addDonorLine(fullLine, minPrefix, maxPrefix, mirrorDonors);

        if (!countAsFinal) return true;
        if (appender.isOpen()) {
            QString ioErr;
            if (!appender.append(vr.sfen, vr.pv, true, &ioErr)) {
                ioFailed = true;
                ioErrorCode = CliOutput::failEvent(ErrorKind::FileError,
                                                   QStringLiteral("Failed to write output file: %1").arg(ioErr));
                return false;
            }
        }
        ++emitted;
        const double eff = vr.attackPieces > 0
            ? static_cast<double>(vr.plies) / static_cast<double>(vr.attackPieces)
            : 0.0;
        QJsonObject posObj;
        posObj[QStringLiteral("index")] = emitted;
        posObj[QStringLiteral("round")] = round;
        posObj[QStringLiteral("sfen")] = vr.sfen;
        posObj[QStringLiteral("pv")] = QJsonArray::fromStringList(vr.pv);
        posObj[QStringLiteral("plies")] = vr.plies;
        posObj[QStringLiteral("attack_pieces")] = vr.attackPieces;
        posObj[QStringLiteral("efficiency")] = std::round(eff * 100.0) / 100.0;
        if (const auto metrics = TsumeLineMetrics::analyzeLine(vr.sfen, vr.pv)) {
            posObj[QStringLiteral("mdl_bits")] = std::round(metrics->positionMdlBits * 10.0) / 10.0;
            posObj[QStringLiteral("logical_depth")] = std::round(metrics->logicalDepthIndex * 100.0) / 100.0;
        }
        posObj[QStringLiteral("prefix_plies")] = cand.prefixPlies;
        posObj[QStringLiteral("suffix_plies")] = cand.suffixPlies;
        posObj[QStringLiteral("net_attack_delta")] = cand.netAttackDelta;
        posObj[QStringLiteral("splice_mode")] = cand.spliceMode;
        posObj[QStringLiteral("hops")] = cand.hops;
        if (cand.infixCutPly > 0) posObj[QStringLiteral("infix_cut_ply")] = cand.infixCutPly;
        posObj[QStringLiteral("cross_lineage")] = cand.crossLineage;
        posObj[QStringLiteral("mirrored_donor")] = cand.mirroredDonor;
        posObj[QStringLiteral("removed_pieces")] = vr.removedPieces;
        posObj[QStringLiteral("verify_queries")] = vr.queries;
        posObj[QStringLiteral("elapsed_ms")] = static_cast<double>(timer.elapsed());
        CliOutput::printEvent(QStringLiteral("position"), posObj);
        return true;
    }

    QStringList runRound(const QStringList& suffixLines, int round, LocalStrictVerifier& verifier,
                         const std::atomic_bool& stopFlag)
    {
        const std::vector<SuffixItem> orderedSuffixes = buildOrderedSuffixes(suffixLines, round);
        const bool isIntermediateExact = (targetMoves > 0 && round < iterations && verify);
        QStringList roundNewLines;

        for (const SuffixItem& suf : orderedSuffixes) {
            QCoreApplication::processEvents();
            if (stopFlag.load(std::memory_order_relaxed) || emitted >= maxPositions || ioFailed) break;

            TsumeExonSplicer::Options opts = baseOpts;
            if (isIntermediateExact) {
                opts.targetMoves = 0;
                opts.minTargetMoves = suf.plies + 2;
                opts.maxTargetMoves = targetMoves;
            }
            const QList<TsumeExonSplicer::SplicedCandidate> prefixCands =
                index.spliceOntoLine(suf.line, opts, rng, &seenSfens);
            QList<TsumeExonSplicer::SplicedCandidate> fbaCands;
            if (enableFbaMultihop) {
                TsumeExonSplicer::Options fbaOpts = opts;
                fbaOpts.maxCandidates = std::max(1, opts.maxCandidates / 5);
                fbaCands = index.spliceFbaTwoHopOntoLine(suf.line, fbaOpts, rng, &seenSfens);
            }
            QList<TsumeExonSplicer::SplicedCandidate> infixCands;
            if (enableInfix && index.intronCount() > 0) {
                TsumeExonSplicer::Options inOpts = opts;
                inOpts.maxCandidates = std::max(2, opts.maxCandidates / 4);
                infixCands = index.spliceInfixOntoLine(suf.line, inOpts, rng, &seenSfens);
            }
            const QList<TsumeExonSplicer::SplicedCandidate> candidates =
                interleaveCandidates(prefixCands, infixCands, fbaCands);
            int acceptedFromSuffix = 0;
            for (const auto& cand : candidates) {
                QCoreApplication::processEvents();
                if (stopFlag.load(std::memory_order_relaxed) || emitted >= maxPositions || ioFailed) break;
                if (acceptedFromSuffix >= maxPerSuffix) break;
                ++generated;

                if (!verify) {
                    if (emitUnverified(cand, round)) ++acceptedFromSuffix;
                } else {
                    const int vTarget = isIntermediateExact ? 0 : targetMoves;
                    const int vMin = isIntermediateExact ? (suf.plies + 2) : minTarget;
                    const int vMax = isIntermediateExact ? targetMoves : maxTarget;
                    const auto vr = verifier.verifyAndTrim(cand.sfen, vTarget, vMin, vMax);
                    if (stopFlag.load(std::memory_order_relaxed)) break;
                    if (vr.skippedByImmune) {
                        ++skippedImmune;
                    } else if (!vr.unique) {
                        ++verifiedRejected;
                        if (!vr.learnedEpitope.isEmpty()) {
                            QJsonObject epObj;
                            epObj[QStringLiteral("token")] = vr.learnedEpitope;
                            CliOutput::printEvent(QStringLiteral("epitope"), epObj);
                        }
                    } else {
                        const bool isFinal = (targetMoves == 0 || vr.plies == targetMoves);
                        if (emitVerified(vr, cand, round, roundNewLines, isFinal)) {
                            ++acceptedFromSuffix;
                        }
                    }
                }
                maybeEmitProgress();
            }
        }
        return roundNewLines;
    }
    std::optional<int> initialize(const QJsonObject& params, QStringList& suffixLinesOut)
    {
        targetMoves = params.value(QStringLiteral("target_moves")).toInt();
        if (targetMoves != 0 && !TsumeGeneratorLimits::isTargetMoves(targetMoves)) {
            return CliOutput::failEvent(ErrorKind::InvalidArgument, QStringLiteral("target_moves must be 0 or an odd number"));
        }
        minTarget = params.value(QStringLiteral("min_target_moves")).toInt();
        maxTarget = params.value(QStringLiteral("max_target_moves")).toInt();
        if (minTarget > maxTarget) {
            return CliOutput::failEvent(ErrorKind::InvalidArgument, QStringLiteral("min_target_moves must be <= max_target_moves"));
        }
        minPrefix = params.value(QStringLiteral("min_prefix_plies")).toInt();
        maxPrefix = params.value(QStringLiteral("max_prefix_plies")).toInt();
        if (minPrefix > maxPrefix) {
            return CliOutput::failEvent(ErrorKind::InvalidArgument, QStringLiteral("min_prefix_plies must be <= max_prefix_plies"));
        }

        const QString outputPath = params.value(QStringLiteral("output_path")).toString();
        if (!outputPath.isEmpty()) {
            if (const auto failure = OutputPath::check(outputPath, true, QString())) {
                return CliOutput::failEvent(failure->kind, failure->message);
            }
        }
        if (const auto failed = appendSpliceInputLines(params.value(QStringLiteral("suffix_file")).toString(),
                                                       QStringLiteral("suffix_file"), suffixLinesOut)) {
            return *failed;
        }
        QStringList donorLines;
        const QString donorPath = params.value(QStringLiteral("donor_file")).toString();
        if (!donorPath.isEmpty()) {
            if (const auto failed = appendSpliceInputLines(donorPath, QStringLiteral("donor_file"), donorLines)) {
                return *failed;
            }
        } else {
            donorLines = suffixLinesOut;
        }
        QStringList excludeLines;
        if (const auto failed = appendSpliceInputLines(params.value(QStringLiteral("exclude_file")).toString(),
                                                       QStringLiteral("exclude_file"), excludeLines)) {
            return *failed;
        }

        maxPositions = params.value(QStringLiteral("max_positions")).toInt();
        verify = params.value(QStringLiteral("verify")).toBool();
        iterations = verify ? std::max(1, params.value(QStringLiteral("iterations")).toInt()) : 1;
        maxPerSuffix = std::max(1, params.value(QStringLiteral("max_per_suffix")).toInt());
        minEffX10 = std::max(0, params.value(QStringLiteral("min_efficiency_x10")).toInt());
        preferZeroLoss = params.value(QStringLiteral("prefer_zero_loss")).toBool();
        mirrorDonors = params.value(QStringLiteral("mirror_donors")).toBool();
        enableInfix = params.value(QStringLiteral("enable_infix")).toBool();
        enableFbaMultihop = params.value(QStringLiteral("enable_fba_multihop")).toBool();
        enableImmuneFilter = params.value(QStringLiteral("immune_filter")).toBool();
        excludeSimilar = params.value(QStringLiteral("exclude_similar")).toBool();
        addRemaining = params.value(QStringLiteral("add_remaining_to_defender_hand")).toBool();

        if (!outputPath.isEmpty()) {
            const QString headerLine = QStringLiteral("# ShogiBoardQ splice-tsume %1 verify=%2 started=%3")
                                           .arg(QStringLiteral(APP_VERSION), verify ? QStringLiteral("true") : QStringLiteral("false"),
                                                QDateTime::currentDateTime().toString(Qt::ISODate));
            QString ioError;
            if (!appender.open(outputPath, {headerLine}, &ioError)) {
                return CliOutput::failEvent(ErrorKind::FileError,
                                            QStringLiteral("Cannot open output_path: %1").arg(ioError));
            }
        }

        timer.start();
        for (const QString& line : donorLines) {
            if (minEffX10 > 0 && !passesEfficiencyFilter(line, minEffX10)) continue;
            index.addDonorLine(line, minPrefix, maxPrefix, mirrorDonors);
        }
        for (const QString& line : suffixLinesOut) registerExisting(line);
        for (const QString& line : donorLines) registerExisting(line);
        for (const QString& line : excludeLines) registerExisting(line);

        const int rngSeedParam = params.value(QStringLiteral("rng_seed")).toInt();
        rng.seed(rngSeedParam > 0
            ? static_cast<std::uint64_t>(rngSeedParam)
            : static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));

        baseOpts.targetMoves = targetMoves;
        baseOpts.minTargetMoves = minTarget;
        baseOpts.maxTargetMoves = maxTarget;
        baseOpts.maxCandidates = std::min(32, std::max(maxPerSuffix * 2, maxPositions));
        baseOpts.preferCrossLineage = true;
        baseOpts.preferZeroLoss = preferZeroLoss;
        baseOpts.filterZeroMode = true;
        baseOpts.useWideJunction = params.value(QStringLiteral("wide_junction")).toBool();
        baseOpts.limits.maxAttackPieces = params.value(QStringLiteral("max_attack_pieces")).toInt();
        baseOpts.limits.maxDefendPieces = params.value(QStringLiteral("max_defend_pieces")).toInt();
        baseOpts.limits.maxTotalBoardPieces = params.value(QStringLiteral("max_total_board_pieces")).toInt();
        baseOpts.limits.addRemainingToDefenderHand = addRemaining;

        QJsonObject started;
        started[QStringLiteral("suffixes")] = static_cast<int>(suffixLinesOut.size());
        started[QStringLiteral("donors")] = index.donorCount();
        started[QStringLiteral("exons")] = index.exonCount();
        started[QStringLiteral("zero_loss_exons")] = index.zeroLossExonCount();
        started[QStringLiteral("introns")] = index.intronCount();
        started[QStringLiteral("junction_keys")] = index.junctionKeyCount();
        started[QStringLiteral("target_moves")] = targetMoves;
        started[QStringLiteral("min_target_moves")] = minTarget;
        started[QStringLiteral("max_target_moves")] = maxTarget;
        started[QStringLiteral("max_positions")] = maxPositions;
        started[QStringLiteral("iterations")] = iterations;
        started[QStringLiteral("prefer_zero_loss")] = preferZeroLoss;
        started[QStringLiteral("mirror_donors")] = mirrorDonors;
        started[QStringLiteral("enable_infix")] = enableInfix;
        started[QStringLiteral("enable_fba_multihop")] = enableFbaMultihop;
        started[QStringLiteral("immune_filter")] = enableImmuneFilter;
        started[QStringLiteral("verify")] = verify;
        started[QStringLiteral("wide_junction")] = baseOpts.useWideJunction;
        if (!outputPath.isEmpty()) started[QStringLiteral("output_path")] = outputPath;
        CliOutput::printEvent(QStringLiteral("started"), started);
        return std::nullopt;
    }
};

} // namespace

int CliCommands::spliceTsume(const QJsonObject& params)
{
    SpliceSession session;
    QStringList currentSuffixes;
    if (const auto failed = session.initialize(params, currentSuffixes)) return *failed;

    std::atomic_bool stopFlag{false};
    CliStopWatcher watcher(params.value(QStringLiteral("stdin_control")).toBool());
    TsumeImmuneFilter::EpitopeLibrary* immunePtr = session.enableImmuneFilter ? &session.immuneLib : nullptr;
    SpliceStopBridge stopBridge(&stopFlag, immunePtr);
    QObject::connect(&watcher, &CliStopWatcher::stopRequested, &stopBridge, &SpliceStopBridge::onStopRequested);
    QObject::connect(&watcher, &CliStopWatcher::lineReceived, &stopBridge, &SpliceStopBridge::onControlLine);

    LocalStrictVerifier verifier(params.value(QStringLiteral("verify_timeout_ms")).toInt(),
                                 params.value(QStringLiteral("allow_final_move_alternatives")).toBool(),
                                 params.value(QStringLiteral("require_no_surplus")).toBool(),
                                 stopFlag,
                                 immunePtr);

    for (int round = 1; round <= session.iterations; ++round) {
        if (stopFlag.load(std::memory_order_relaxed) || session.emitted >= session.maxPositions
            || session.ioFailed || currentSuffixes.isEmpty()) {
            break;
        }
        const QStringList nextSuffixes = session.runRound(currentSuffixes, round, verifier, stopFlag);
        if (session.iterations > 1 && !session.ioFailed) {
            QJsonObject roundObj;
            roundObj[QStringLiteral("round")] = round;
            roundObj[QStringLiteral("round_verified")] = static_cast<int>(nextSuffixes.size());
            roundObj[QStringLiteral("total_found")] = session.emitted;
            roundObj[QStringLiteral("exons")] = session.index.exonCount();
            roundObj[QStringLiteral("zero_loss_exons")] = session.index.zeroLossExonCount();
            roundObj[QStringLiteral("elapsed_ms")] = static_cast<double>(session.timer.elapsed());
            CliOutput::printEvent(QStringLiteral("round_finished"), roundObj);
        }
        currentSuffixes = nextSuffixes;
    }
    if (session.ioFailed) return session.ioErrorCode;

    QJsonObject fin;
    fin[QStringLiteral("generated")] = session.generated;
    fin[QStringLiteral("found")] = session.emitted;
    fin[QStringLiteral("rejected")] = session.verifiedRejected;
    fin[QStringLiteral("skipped_similar")] = session.skippedSimilar;
    fin[QStringLiteral("skipped_immune")] = session.skippedImmune;
    fin[QStringLiteral("immune_epitopes")] = session.immuneLib.size();
    fin[QStringLiteral("stopped")] = stopFlag.load(std::memory_order_relaxed);
    fin[QStringLiteral("elapsed_ms")] = static_cast<double>(session.timer.elapsed());
    CliOutput::printEvent(QStringLiteral("finished"), fin);
    return 0;
}

#include "clicommands_splice.moc"
