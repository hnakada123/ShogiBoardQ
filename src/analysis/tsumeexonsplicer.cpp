/// @file tsumeexonsplicer.cpp
/// @brief De Bruijn 局所 k-mer 索引と DMRG 左掃引逆適用による長手数詰将棋キメラ合成の実装

#include "tsumeexonsplicer.h"

#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "tsumeretrogradeops.h"
#include "usimove.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace TsumeExonSplicer {
namespace {

using shogi::Color;
using shogi::PieceType;

PieceType parseDropPiece(QChar ch)
{
    switch (ch.toLatin1()) {
    case 'P': return PieceType::Pawn;
    case 'L': return PieceType::Lance;
    case 'N': return PieceType::Knight;
    case 'S': return PieceType::Silver;
    case 'G': return PieceType::Gold;
    case 'B': return PieceType::Bishop;
    case 'R': return PieceType::Rook;
    default: return PieceType::Empty;
    }
}

bool splitSfenMovesLine(const QString& rawLine, QString& sfenOut, QStringList& pvOut)
{
    const QString trimmed = rawLine.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) return false;
    const qsizetype movesIdx = trimmed.indexOf(QLatin1String(" moves "));
    if (movesIdx < 0) return false;
    sfenOut = trimmed.left(movesIdx).trimmed();
    pvOut = trimmed.mid(movesIdx + 7).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return !sfenOut.isEmpty() && !pvOut.isEmpty();
}

int countAttackPieces(const shogi::Position& pos)
{
    int total = 0;
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        if (pos.piece_at(sq) > 0) ++total;
    }
    for (int k = 1; k <= 7; ++k) {
        total += pos.hand_count(Color::Black, static_cast<PieceType>(k));
    }
    return total;
}

shogi::Position mirrorPositionHorizontal(const shogi::Position& src)
{
    shogi::Position dst;
    dst.clear_board();
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        const int piece = src.piece_at(sq);
        if (shogi::is_empty(piece)) continue;
        const int r = shogi::square_row(sq);
        const int c = 8 - shogi::square_col(sq);
        dst.set_piece(shogi::make_square(r, c), shogi::piece_color(piece), shogi::piece_type(piece));
    }
    for (int k = 1; k <= 7; ++k) {
        const auto pt = static_cast<PieceType>(k);
        dst.set_hand_count(Color::Black, pt, src.hand_count(Color::Black, pt));
        dst.set_hand_count(Color::White, pt, src.hand_count(Color::White, pt));
    }
    dst.set_side_to_move(src.side_to_move());
    return dst;
}

std::optional<QStringList> mirrorPvHorizontal(const QStringList& pv)
{
    QStringList out;
    out.reserve(pv.size());
    for (const QString& mv : pv) {
        const std::optional<UsiMove> parsed = UsiMove::parse(mv);
        if (!parsed) return std::nullopt;
        const int toFile = 10 - parsed->to.file;
        const QChar toRank = QChar('a' + (parsed->to.rank - 1));
        if (parsed->isDrop()) {
            out.append(QStringLiteral("%1*%2%3").arg(mv.at(0)).arg(toFile).arg(toRank));
        } else {
            const int fromFile = 10 - parsed->from.file;
            const QChar fromRank = QChar('a' + (parsed->from.rank - 1));
            QString token = QStringLiteral("%1%2%3%4").arg(fromFile).arg(fromRank).arg(toFile).arg(toRank);
            if (parsed->promote) token += QLatin1Char('+');
            out.append(token);
        }
    }
    return out;
}

} // namespace

std::string kmer3x3WithKing(const shogi::Position& pos)
{
    const int ksq = pos.find_king(Color::White);
    if (ksq < 0) return {};
    const int kr = shogi::square_row(ksq);
    const int kc = shogi::square_col(ksq);
    std::string key;
    key.reserve(12);
    key.push_back(static_cast<char>('0' + kr));
    key.push_back(static_cast<char>('0' + kc));
    key.push_back(':');
    for (int dr = -1; dr <= 1; ++dr) {
        for (int dc = -1; dc <= 1; ++dc) {
            const int r = kr + dr;
            const int c = kc + dc;
            if (!shogi::is_on_board(r, c)) {
                key.push_back('#');
            } else {
                const int piece = pos.piece_at(shogi::make_square(r, c));
                key.push_back(static_cast<char>(piece + 64));
            }
        }
    }
    return key;
}

QString lineageKeyTail8(const QString& sfen, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return {};
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return {};
    for (const QString& mv : pv) {
        if (!pos.apply_usi_move(mv.toStdString())) return {};
    }
    const int ksq = pos.find_king(Color::White);
    if (ksq < 0) return {};
    const int kr = shogi::square_row(ksq);
    const int kc = shogi::square_col(ksq);
    const int endIdx = std::max(0, static_cast<int>(pv.size()) - 1);
    const int startIdx = std::max(0, endIdx - 8);

    auto build = [&](int sign) -> QString {
        QString out;
        for (int i = startIdx; i < endIdx; ++i) {
            const QString& mv = pv.at(i);
            const std::optional<UsiMove> parsed = UsiMove::parse(mv);
            if (!parsed) return {};
            if (parsed->isDrop()) {
                const int tc = 9 - parsed->to.file;
                const int tr = parsed->to.rank - 1;
                out += QStringLiteral("D%1:%2,%3;").arg(mv.at(0)).arg(sign * (tc - kc)).arg(tr - kr);
            } else {
                const int fc = 9 - parsed->from.file;
                const int fr = parsed->from.rank - 1;
                const int tc = 9 - parsed->to.file;
                const int tr = parsed->to.rank - 1;
                out += QStringLiteral("M%1,%2>%3,%4%5;")
                           .arg(sign * (fc - kc))
                           .arg(fr - kr)
                           .arg(sign * (tc - kc))
                           .arg(tr - kr)
                           .arg(parsed->promote ? QLatin1Char('+') : QLatin1Char('.'));
            }
        }
        return out;
    };
    const QString a = build(1);
    const QString b = build(-1);
    return a < b ? a : b;
}

std::optional<shogi::Position> unwindLeftSweep(const shogi::Position& targetPos,
                                               const std::vector<PrefixStep>& steps,
                                               const TsumeEditBoard::Limits& limits)
{
    if (steps.empty() || steps.size() % 2 != 0) return std::nullopt;
    shogi::Position cur = targetPos;

    for (std::size_t idx = steps.size(); idx > 0; --idx) {
        const PrefixStep& step = steps[idx - 1];
        const Color moverColor = step.isBlack ? Color::Black : Color::White;
        const PieceType landedPt = step.promoted ? shogi::promote(step.movedOrigPt) : step.movedOrigPt;

        const int pcAtTo = cur.piece_at(step.toSq);
        if (shogi::is_empty(pcAtTo) || shogi::piece_color(pcAtTo) != moverColor
            || shogi::piece_type(pcAtTo) != landedPt) {
            return std::nullopt;
        }

        if (step.isDrop) {
            cur.set_piece(step.toSq, moverColor, PieceType::Empty);
            if (moverColor == Color::Black) {
                const int nextHand = cur.hand_count(Color::Black, step.movedOrigPt) + 1;
                if (!cur.set_hand_count(Color::Black, step.movedOrigPt, nextHand)) return std::nullopt;
            }
        } else {
            if (step.fromSq < 0 || !shogi::is_empty(cur.piece_at(step.fromSq))) return std::nullopt;
            cur.set_piece(step.toSq, moverColor, PieceType::Empty);
            cur.set_piece(step.fromSq, moverColor, step.movedOrigPt);
            if (step.capturedPiece != 0) {
                const Color capColor = shogi::piece_color(step.capturedPiece);
                const PieceType capPt = shogi::piece_type(step.capturedPiece);
                if (moverColor == Color::Black) {
                    const PieceType unp = shogi::unpromote(capPt);
                    const int curHand = cur.hand_count(Color::Black, unp);
                    if (curHand <= 0 || !cur.set_hand_count(Color::Black, unp, curHand - 1)) {
                        return std::nullopt;
                    }
                }
                cur.set_piece(step.toSq, capColor, capPt);
            }
        }
        cur.set_side_to_move(moverColor);
    }

    if (!TsumePositionOps::finalizeSingleKingPosition(cur, Color::Black, limits)) return std::nullopt;
    if (cur.is_in_check(Color::White)) return std::nullopt;

    // 順方向ラウンドトリップ厳密検証：連続王手で targetPos と盤面・攻方持駒が厳密一致すること
    shogi::Position probe = cur;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (!probe.apply_usi_move(steps[i].usi)) return std::nullopt;
        const bool isAttack = (i % 2 == 0);
        if (isAttack && !probe.is_in_check(Color::White)) return std::nullopt;
        if (!isAttack && probe.is_in_check(Color::White)) return std::nullopt;
    }
    if (!TsumePositionOps::samePosition(probe, targetPos)) return std::nullopt;
    return cur;
}

std::uint64_t ExonIndex::wideJunctionKey(int kingSq, int lastToSq, int lastLandedPiece)
{
    return (static_cast<std::uint64_t>(kingSq) << 20)
         | (static_cast<std::uint64_t>(lastToSq) << 10)
         | static_cast<std::uint64_t>(lastLandedPiece + 64);
}

void ExonIndex::clear()
{
    m_donorCount = 0;
    m_zeroLossExonCount = 0;
    m_exons.clear();
    m_byKmer3x3.clear();
    m_byWideKey.clear();
    m_seenExonSigs.clear();
}

bool ExonIndex::indexDonorSequence(const shogi::Position& startPos, const QStringList& pv,
                                   const QString& donorLineage, int minPrefixPlies, int maxPrefixPlies,
                                   bool mirrored)
{
    const int pvSize = static_cast<int>(pv.size());
    const int clampedMin = std::max(2, (minPrefixPlies % 2 == 0) ? minPrefixPlies : (minPrefixPlies + 1));
    const int clampedMax = std::min(maxPrefixPlies, pvSize - 3);
    if (clampedMin > clampedMax) return false;

    shogi::Position pos = startPos;
    const int startAttack = countAttackPieces(pos);
    std::vector<PrefixStep> accSteps;
    accSteps.reserve(static_cast<std::size_t>(clampedMax));
    std::string moveSig;
    int sacrifices = 0;
    bool addedAny = false;

    for (int i = 0; i < clampedMax; ++i) {
        const QString& mv = pv.at(i);
        const std::optional<UsiMove> parsed = UsiMove::parse(mv);
        if (!parsed) return addedAny;

        PrefixStep step;
        step.usi = mv.toStdString();
        step.isBlack = (pos.side_to_move() == Color::Black);
        step.isDrop = parsed->isDrop();
        step.toSq = shogi::make_square(parsed->to.rank - 1, 9 - parsed->to.file);
        step.promoted = parsed->promote;
        if (step.isDrop) {
            step.movedOrigPt = parseDropPiece(mv.at(0));
            if (step.movedOrigPt == PieceType::Empty) return addedAny;
        } else {
            step.fromSq = shogi::make_square(parsed->from.rank - 1, 9 - parsed->from.file);
            const int piece = pos.piece_at(step.fromSq);
            if (shogi::is_empty(piece)) return addedAny;
            step.movedOrigPt = shogi::piece_type(piece);
            step.capturedPiece = pos.piece_at(step.toSq);
            if (!step.isBlack && step.capturedPiece > 0) ++sacrifices;
        }

        if (!pos.apply_usi_move(step.usi)) return addedAny;
        if (step.isBlack && !pos.is_in_check(Color::White)) return addedAny;
        if (!step.isBlack && pos.is_in_check(Color::White)) return addedAny;

        accSteps.push_back(step);
        moveSig += step.usi;
        moveSig.push_back(';');

        const int len = i + 1;
        if (len < clampedMin || len % 2 != 0) continue;
        const int endKingSq = pos.find_king(Color::White);
        if (endKingSq < 0) return addedAny;
        const std::string kmer = kmer3x3WithKing(pos);
        if (kmer.empty()) continue;

        std::string exonSig = kmer;
        exonSig.push_back('|');
        exonSig += moveSig;
        if (!m_seenExonSigs.insert(exonSig).second) continue;

        PrefixExon exon;
        exon.plies = len;
        exon.endKingSq = endKingSq;
        exon.lastToSq = step.toSq;
        exon.lastLandedPiece = pos.piece_at(step.toSq);
        exon.netAttackDelta = startAttack - countAttackPieces(pos);
        exon.sacrifices = sacrifices;
        exon.mirrored = mirrored;
        exon.kmer3x3King = kmer;
        exon.donorLineage = donorLineage;
        exon.steps = accSteps;

        if (exon.netAttackDelta <= 0) ++m_zeroLossExonCount;
        const std::size_t exonIdx = m_exons.size();
        m_exons.push_back(std::move(exon));
        m_byKmer3x3[kmer].push_back(exonIdx);
        m_byWideKey[wideJunctionKey(endKingSq, step.toSq, m_exons[exonIdx].lastLandedPiece)].push_back(exonIdx);
        addedAny = true;
    }
    return addedAny;
}

bool ExonIndex::addDonorLine(const QString& rawLine, int minPrefixPlies, int maxPrefixPlies, bool includeMirrored)
{
    QString sfen;
    QStringList pv;
    if (!splitSfenMovesLine(rawLine, sfen, pv)) return false;
    const int pvSize = static_cast<int>(pv.size());
    if (pvSize < 5 || pvSize % 2 == 0 || pvSize > TsumeGeneratorLimits::kMaxTargetMoves) return false;

    shogi::Position pos;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, pos)) return false;
    if (pos.side_to_move() != Color::Black || pos.is_in_check(Color::White)) return false;

    const QString donorLineage = lineageKeyTail8(sfen, pv);
    bool addedAny = indexDonorSequence(pos, pv, donorLineage, minPrefixPlies, maxPrefixPlies, false);
    if (includeMirrored) {
        if (const auto mirroredPv = mirrorPvHorizontal(pv)) {
            const shogi::Position mirroredPos = mirrorPositionHorizontal(pos);
            addedAny = indexDonorSequence(mirroredPos, *mirroredPv, donorLineage,
                                          minPrefixPlies, maxPrefixPlies, true) || addedAny;
        }
    }
    if (addedAny) ++m_donorCount;
    return addedAny;
}

QList<SplicedCandidate> ExonIndex::spliceOntoLine(const QString& suffixLine, const Options& options,
                                                  std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    QString sfen;
    QStringList pv;
    if (!splitSfenMovesLine(suffixLine, sfen, pv)) return {};
    const int suffixPlies = static_cast<int>(pv.size());
    if (suffixPlies < 1 || suffixPlies % 2 == 0) return {};
    const QString suffixLineage = lineageKeyTail8(sfen, pv);
    return spliceOntoPosition(sfen, suffixPlies, suffixLineage, options, rng, externalSeen);
}

std::vector<std::size_t> ExonIndex::collectOrderedCandidates(const shogi::Position& targetPos, int suffixPlies,
                                                             const QString& suffixLineage, const Options& options,
                                                             std::mt19937_64& rng) const
{
    std::vector<std::size_t> rawIndices;
    if (!options.useWideJunction) {
        const auto it = m_byKmer3x3.find(kmer3x3WithKing(targetPos));
        if (it == m_byKmer3x3.end()) return {};
        rawIndices = it->second;
    } else {
        const int kingSq = targetPos.find_king(Color::White);
        if (kingSq < 0) return {};
        std::unordered_set<std::size_t> dedupIdx;
        for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
            const int pc = targetPos.piece_at(sq);
            if (shogi::is_empty(pc)) continue;
            const auto it = m_byWideKey.find(wideJunctionKey(kingSq, sq, pc));
            if (it == m_byWideKey.end()) continue;
            for (const std::size_t idx : it->second) {
                if (dedupIdx.insert(idx).second) rawIndices.push_back(idx);
            }
        }
    }
    if (rawIndices.empty()) return {};

    // 優先度バケット（0: 最優先 .. 3: 低優先）へ振り分け、各バケット内をシャッフルして多様性を保つ
    std::vector<std::size_t> buckets[4];
    for (const std::size_t idx : rawIndices) {
        const PrefixExon& exon = m_exons[idx];
        const int expected = suffixPlies + exon.plies;
        if (options.targetMoves > 0) {
            if (expected != options.targetMoves) continue;
        } else if (expected < options.minTargetMoves || expected > options.maxTargetMoves) {
            continue;
        }
        const bool isCross = !suffixLineage.isEmpty() && !exon.donorLineage.isEmpty()
                          && (exon.donorLineage != suffixLineage);
        int bucket = 3;
        if (options.preferZeroLoss) {
            if (isCross && exon.netAttackDelta <= 0) bucket = 0;
            else if (exon.netAttackDelta <= 0 || (isCross && exon.netAttackDelta <= 1)) bucket = 1;
            else if (isCross) bucket = 2;
        } else {
            bucket = (options.preferCrossLineage && isCross) ? 0 : 1;
        }
        buckets[bucket].push_back(idx);
    }

    std::vector<std::size_t> ordered;
    for (auto& b : buckets) {
        if (b.empty()) continue;
        std::shuffle(b.begin(), b.end(), rng);
        ordered.insert(ordered.end(), b.begin(), b.end());
    }
    return ordered;
}

QList<SplicedCandidate> ExonIndex::spliceOntoPosition(const QString& suffixSfen, int suffixPlies,
                                                      const QString& suffixLineage, const Options& options,
                                                      std::mt19937_64& rng, QSet<QString>* externalSeen) const
{
    QList<SplicedCandidate> out;
    if (m_exons.empty() || options.maxCandidates <= 0 || suffixPlies < 1 || suffixPlies % 2 == 0) {
        return out;
    }

    shogi::Position targetPos;
    if (!TsumePositionOps::loadSingleKingProblem(suffixSfen, targetPos)) return out;
    if (targetPos.side_to_move() != Color::Black || targetPos.is_in_check(Color::White)) return out;

    const std::vector<std::size_t> ordered =
        collectOrderedCandidates(targetPos, suffixPlies, suffixLineage, options, rng);
    if (ordered.empty()) return out;

    QSet<QString> localSeen;
    QSet<QString>& seen = externalSeen ? *externalSeen : localSeen;
    const QString normTarget = TsumePositionOps::toSfenMoveOne(targetPos);

    for (const std::size_t idx : ordered) {
        if (out.size() >= options.maxCandidates) break;
        const PrefixExon& exon = m_exons[idx];
        const std::optional<shogi::Position> chimera = unwindLeftSweep(targetPos, exon.steps, options.limits);
        if (!chimera) continue;

        const QString chimeraSfen = TsumePositionOps::toSfenMoveOne(*chimera);
        if (chimeraSfen == normTarget || seen.contains(chimeraSfen)) continue;

        if (options.filterZeroMode && !exon.steps.empty()) {
            const QString firstMove = QString::fromStdString(exon.steps.front().usi);
            if (TsumeRetrogradeOps::hasImmediatePromotionZeroMode(chimeraSfen, firstMove)) {
                continue;
            }
        }

        seen.insert(chimeraSfen);
        SplicedCandidate cand;
        cand.sfen = chimeraSfen;
        cand.expectedPlies = suffixPlies + exon.plies;
        cand.prefixPlies = exon.plies;
        cand.suffixPlies = suffixPlies;
        cand.netAttackDelta = exon.netAttackDelta;
        cand.crossLineage = !suffixLineage.isEmpty() && !exon.donorLineage.isEmpty()
                         && (exon.donorLineage != suffixLineage);
        cand.mirroredDonor = exon.mirrored;
        cand.expectedPrefix.reserve(static_cast<qsizetype>(exon.steps.size()));
        for (const PrefixStep& s : exon.steps) {
            cand.expectedPrefix.append(QString::fromStdString(s.usi));
        }
        out.append(std::move(cand));
    }

    return out;
}

} // namespace TsumeExonSplicer
