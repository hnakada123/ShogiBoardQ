/// @file tsumelinemetrics.cpp
/// @brief 詰将棋の局面と詰み手順の評価の実装

#include "tsumelinemetrics.h"

#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "usimove.h"

#include <position.h>
#include <types.h>

#include <QHash>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace TsumeLineMetrics {
namespace {

using shogi::Color;
using shogi::PieceType;

int countImmediateMatesInPos(const shogi::Position& position)
{
    if (position.side_to_move() != Color::Black || position.is_in_check(Color::White)) return 0;
    return static_cast<int>(TsumePositionOps::findImmediateMates(position).size());
}

/// 81マス＋持駒種の軽量ビットマスク（玉マスを除外した純粋因果結合の計測用）
struct CausalMask {
    shogi::Bitboard squares;
    std::uint32_t hand = 0;

    void setSquare(int sq)
    {
        if (sq >= 0 && sq < shogi::kSquareCount) squares.set(sq);
    }

    void setHand(PieceType pt)
    {
        const int idx = static_cast<int>(shogi::unpromote(pt));
        if (idx >= 1 && idx <= 7) hand |= (std::uint32_t{1} << idx);
    }

    bool intersects(const CausalMask& other) const
    {
        return (squares & other.squares).any() || ((hand & other.hand) != 0U);
    }
};

/// 開始局面と PV の基本前提（奇数手数・先手手番・片玉後手玉・王手なし）を検査し、初期後手玉マスを返す（不正時は -1）
int validateStartPosition(const shogi::Position& pos, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() % 2 == 0 || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return -1;
    if (pos.side_to_move() != Color::Black || pos.is_in_check(Color::White)) return -1;
    if (pos.find_king(Color::Black) >= 0) return -1;
    return pos.find_king(Color::White);
}

void updateCausalStep(const shogi::Position& pos, const UsiMove& parsed, bool isAttack,
                      int fromSq, int toSq, int prevKing, int plyIndex,
                      const CausalMask& prevNonKingOut, CausalMask& curNonKingOut, int& nonKingCausalDeps)
{
    if (isAttack) {
        CausalMask atkIn;
        if (parsed.isDrop()) {
            const PieceKind dropKind = pieceKind(parsed.drop);
            if (isDropKind(dropKind)) atkIn.setHand(TsumePositionOps::toShogiPieceKind(dropKind));
            atkIn.setSquare(toSq);
        } else {
            atkIn.setSquare(fromSq);
            atkIn.setSquare(toSq);
            atkIn.squares |= shogi::Position::between_squares(fromSq, toSq);
        }
        if (plyIndex > 0 && prevNonKingOut.intersects(atkIn)) ++nonKingCausalDeps;

        curNonKingOut = CausalMask{};
        curNonKingOut.setSquare(toSq);
        if (fromSq >= 0) curNonKingOut.setSquare(fromSq);
        const int captured = pos.piece_at(toSq);
        if (captured < 0) curNonKingOut.setHand(shogi::piece_type(captured));
    } else if (parsed.isDrop() || fromSq != prevKing) {
        // 玉自身の移動は連続王手で必ず次手に関わるため、玉以外の盤面変化だけを非玉因果出力に記録
        if (fromSq >= 0) curNonKingOut.setSquare(fromSq);
        curNonKingOut.setSquare(toSq);
    }
}

bool isCapturedPromotionZeroMode(const shogi::Position& pos, const QString& moveStr, const UsiMove& parsed,
                                 int fromSq, int toSq, const QStringList& pv, int plyIndex)
{
    if (parsed.isDrop() || fromSq < 0 || plyIndex + 1 >= pv.size()) return false;
    const std::optional<UsiMove> nextParsed = UsiMove::parse(pv.at(plyIndex + 1));
    if (!nextParsed || nextParsed->isDrop()) return false;
    if (TsumePositionOps::toShogiSquare(nextParsed->to) != toSq) return false;
    const std::optional<shogi::Move> move = TsumePositionOps::parseUsiMove(pos, moveStr);
    return move && TsumePositionOps::isAlternatePromotionCheck(pos, *move);
}

/// scripts/tsume_diversity.py の canonical() と厳密に同一順序を持つ整数タプル表現
/// Python では ("drop", pieceChar, dx, dy) と ("move", fx, fy, tx, ty, promoted) をタプル比較する。
/// "drop" < "move" なので kind=0(drop) / kind=1(move) として整数タプル比較する。
struct RelativeMoveTuple {
    int kind = 0;        ///< 0 = drop, 1 = move
    int dropChar = 0;    ///< drop のみ: ASCII コード
    int fx = 0;          ///< move のみ: 開始筋相対値
    int fy = 0;          ///< move のみ: 開始段相対値
    int tx = 0;          ///< 移動/打ち先筋相対値
    int ty = 0;          ///< 移動/打ち先段相対値
    int promoted = 0;    ///< move のみ: 0 or 1

    auto asTuple() const
    {
        return std::tie(kind, dropChar, fx, fy, tx, ty, promoted);
    }

    bool operator<(const RelativeMoveTuple& other) const { return asTuple() < other.asTuple(); }
    bool operator==(const RelativeMoveTuple& other) const { return asTuple() == other.asTuple(); }

    QString formatToken() const
    {
        if (kind == 0) {
            return QStringLiteral("D%1:%2,%3").arg(QChar(dropChar)).arg(tx).arg(ty);
        }
        return QStringLiteral("M%1,%2>%3,%4%5").arg(fx).arg(fy).arg(tx).arg(ty).arg(promoted);
    }
};

bool buildRelativeTuples(const QStringList& moves, int originFile, int originRank, int sign,
                         std::vector<RelativeMoveTuple>& out)
{
    out.clear();
    out.reserve(static_cast<std::size_t>(moves.size()));
    for (const QString& m : moves) {
        const std::optional<UsiMove> parsed = UsiMove::parse(m);
        if (!parsed) return false;
        RelativeMoveTuple t;
        if (parsed->isDrop()) {
            t.kind = 0;
            t.dropChar = static_cast<int>(m.at(0).unicode());
            t.tx = sign * (parsed->to.file - originFile);
            t.ty = (parsed->to.rank - 1) - originRank;
        } else {
            t.kind = 1;
            t.fx = sign * (parsed->from.file - originFile);
            t.fy = (parsed->from.rank - 1) - originRank;
            t.tx = sign * (parsed->to.file - originFile);
            t.ty = (parsed->to.rank - 1) - originRank;
            t.promoted = parsed->promote ? 1 : 0;
        }
        out.push_back(t);
    }
    return true;
}

QString formatTupleList(const std::vector<RelativeMoveTuple>& tuples)
{
    QStringList tokens;
    tokens.reserve(static_cast<qsizetype>(tuples.size()));
    for (const RelativeMoveTuple& tuple : tuples) tokens.append(tuple.formatToken());
    return tokens.join(QLatin1Char(';'));
}

std::uint64_t mix64(std::uint64_t h)
{
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

/// 1手を伏せた手順（その手を "*" にした手順）の識別子を、伏せる手ごとに作る
///
/// 伏せた手順を文字列にすると、手ごとに手順の長さの文字列を作り、手数の2乗の時間とメモリになる。
/// そこで、前から i 手の累積のハッシュと、i+1 手目から後ろの累積のハッシュの組を識別子にする
/// （伏せた手順が同じなら同じ組。違う手順が同じ組になるのは 128 ビットのハッシュの衝突だけ）。
class MaskedLineHashes
{
public:
    explicit MaskedLineHashes(const std::vector<RelativeMoveTuple>& tuples)
        : m_prefix(tuples.size() + 1, kPrefixSeed)
        , m_suffix(tuples.size() + 1, kSuffixSeed)
    {
        const std::size_t n = tuples.size();
        std::vector<std::uint64_t> tokens(n);
        for (std::size_t i = 0; i < n; ++i) {
            tokens[i] = qHash(tuples[i].formatToken(), kTokenSeed);
        }
        for (std::size_t i = 0; i < n; ++i) m_prefix[i + 1] = mix64(m_prefix[i] ^ tokens[i]);
        for (std::size_t i = n; i > 0; --i) m_suffix[i - 1] = mix64(m_suffix[i] ^ tokens[i - 1]);
    }

    /// maskedIndex の手を伏せた手順の識別子（16進の32文字）
    QString key(std::size_t maskedIndex) const
    {
        return QStringLiteral("%1%2")
            .arg(m_prefix[maskedIndex], 16, 16, QLatin1Char('0'))
            .arg(m_suffix[maskedIndex + 1], 16, 16, QLatin1Char('0'));
    }

private:
    static constexpr std::uint64_t kPrefixSeed = 0x6a09e667f3bcc908ULL;
    static constexpr std::uint64_t kSuffixSeed = 0xbb67ae8584caa73bULL;
    static constexpr std::size_t kTokenSeed = 0x3c6ef372U;

    std::vector<std::uint64_t> m_prefix;  ///< m_prefix[i] は先頭から i 手の累積
    std::vector<std::uint64_t> m_suffix;  ///< m_suffix[i] は i 手目から末尾までの累積
};

/// 同じ長さの a・b を、maskedIndex の手を除いて辞書順で比べる（a < b か）。
/// 伏せる手ごとに比べ直さないよう、a と b が最初に違う位置と2番目に違う位置を先に求めておく
class MaskedComparison
{
public:
    MaskedComparison(const std::vector<RelativeMoveTuple>& a, const std::vector<RelativeMoveTuple>& b)
        : m_a(a)
        , m_b(b)
    {
        const std::size_t n = std::min(a.size(), b.size());
        m_first = nextDifference(0, n);
        m_second = m_first < n ? nextDifference(m_first + 1, n) : n;
    }

    bool less(std::size_t maskedIndex) const
    {
        const std::size_t n = std::min(m_a.size(), m_b.size());
        const std::size_t at = m_first != maskedIndex ? m_first : m_second;
        if (at >= n) return m_a.size() < m_b.size();
        return m_a[at] < m_b[at];
    }

private:
    std::size_t nextDifference(std::size_t from, std::size_t n) const
    {
        for (std::size_t i = from; i < n; ++i) {
            if (!(m_a[i] == m_b[i])) return i;
        }
        return n;
    }

    const std::vector<RelativeMoveTuple>& m_a;
    const std::vector<RelativeMoveTuple>& m_b;
    std::size_t m_first = 0;
    std::size_t m_second = 0;
};

double computePositionMdlBits(const shogi::Position& pos)
{
    int boardCount = 0;
    int minR = 9;
    int maxR = -1;
    int minC = 9;
    int maxC = -1;
    std::array<int, 32> typeCounts{};
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        const int piece = pos.piece_at(sq);
        if (piece == 0) continue;
        ++boardCount;
        const int r = shogi::square_row(sq);
        const int c = shogi::square_col(sq);
        minR = std::min(minR, r);
        maxR = std::max(maxR, r);
        minC = std::min(minC, c);
        maxC = std::max(maxC, c);
        ++typeCounts[static_cast<std::size_t>(piece + 15)];
    }
    if (boardCount <= 0) return 100.0;

    const int boxArea = std::max(1, (maxR - minR + 1) * (maxC - minC + 1));
    const double coordBits = std::log2(static_cast<double>(std::max(2, boxArea)));
    double entropy = 0.0;
    for (const int cnt : typeCounts) {
        if (cnt > 0) {
            const double p = static_cast<double>(cnt) / static_cast<double>(boardCount);
            entropy -= p * std::log2(p);
        }
    }
    double handBits = 0.0;
    for (int k = 1; k <= 7; ++k) {
        const int c = pos.hand_count(Color::Black, static_cast<PieceType>(k));
        if (c > 0) handBits += 3.0 + std::log2(static_cast<double>(c + 1));
    }
    return 8.0 + static_cast<double>(boardCount) * (coordBits + entropy + 1.5) + handBits;
}

double computeLogicalDepthIndex(const std::vector<std::string>& relTokens, int plies,
                                double nonKingCausalRatio, double kPosBits)
{
    std::unordered_set<std::string> uniqueBlocks;
    for (std::size_t i = 0; i + 1 < relTokens.size(); i += 2) {
        uniqueBlocks.insert(relTokens[i] + "|" + relTokens[i + 1]);
    }
    std::unordered_set<std::string> lzDict;
    std::string buf;
    int lzPhrases = 0;
    for (const std::string& tok : relTokens) {
        buf += tok;
        buf.push_back(';');
        if (lzDict.find(buf) == lzDict.end()) {
            lzDict.insert(buf);
            ++lzPhrases;
            buf.clear();
        }
    }
    if (!buf.empty()) ++lzPhrases;

    const double nonTrivialPlies = static_cast<double>(plies) * (0.5 + 0.5 * std::clamp(nonKingCausalRatio, 0.0, 1.0));
    const double uniqFactor = static_cast<double>(uniqueBlocks.size())
        / std::max(1.0, static_cast<double>(plies / 2));
    const double causalDepth = nonTrivialPlies * (0.6 + 0.4 * uniqFactor) + 2.0 * static_cast<double>(lzPhrases);
    return 100.0 * causalDepth / std::max(10.0, kPosBits);
}

std::string encodeRelativeToken(const QString& moveStr, const UsiMove& parsed, int kingSq)
{
    const int kr = (kingSq >= 0) ? shogi::square_row(kingSq) : 0;
    const int kc = (kingSq >= 0) ? shogi::square_col(kingSq) : 0;
    const int tr = (parsed.to.rank - 1) - kr;
    const int tc = (9 - parsed.to.file) - kc;
    if (parsed.isDrop()) {
        return std::string(1, 'D') + moveStr.at(0).toLatin1() + ":" + std::to_string(tr) + "," + std::to_string(tc);
    }
    const int fr = (parsed.from.rank - 1) - kr;
    const int fc = (9 - parsed.from.file) - kc;
    std::string tok = "M" + std::to_string(fr) + "," + std::to_string(fc) + ">"
        + std::to_string(tr) + "," + std::to_string(tc);
    if (parsed.promote) tok.push_back('+');
    return tok;
}

} // namespace

int countImmediateMates(const shogi::Position& pos)
{
    return countImmediateMatesInPos(pos);
}

int countImmediateMates(const QString& sfen)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return 0;
    return countImmediateMatesInPos(pos);
}

std::optional<Metrics> analyzeLine(const QString& sfen, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() % 2 == 0 || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) {
        return std::nullopt;
    }
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return std::nullopt;
    return analyzeLine(pos, pv);
}

std::optional<Metrics> analyzeLine(const shogi::Position& startPos, const QStringList& pv)
{
    // 生成できる手数より長い手順は扱わない（種局面・除外・途中保存の手順は外から来る。長い手順を指していくと
    // Shidare の局面の履歴が伸び、解放の再帰でスタックを使い切る）
    const int initialKing = validateStartPosition(startPos, pv);
    if (initialKing < 0) return std::nullopt;
    shogi::Position pos = startPos;

    const int nPlies = static_cast<int>(pv.size());
    Metrics m;
    m.plies = nPlies;
    m.initialKingFile = 9 - shogi::square_col(initialKing);
    m.initialKingRank = shogi::square_row(initialKing) + 1;

    // 開始局面の駒数カウント
    m.attackPieces = TsumePositionOps::countAttackPieces(pos);
    for (int sq = 0; sq < shogi::kSquareCount; ++sq) {
        const int piece = pos.piece_at(sq);
        if (piece < 0 && shogi::piece_type(piece) != PieceType::King) ++m.defendBoardPieces;
    }

    QSet<int> kingSquares;
    kingSquares.insert(initialKing);
    int prevKing = initialKing;
    CausalMask prevNonKingOut;
    CausalMask curNonKingOut;
    int nonKingCausalDeps = 0;

    for (int i = 0; i < nPlies; ++i) {
        if (i == nPlies - 1) m.finalImmediateMates = countImmediateMatesInPos(pos);
        const QString& moveStr = pv.at(i);
        const bool isAttack = (i % 2 == 0);
        const std::optional<UsiMove> parsed = UsiMove::parse(moveStr);
        if (!parsed) return std::nullopt;
        const int toSq = shogi::make_square(parsed->to.rank - 1, 9 - parsed->to.file);
        const int fromSq = parsed->isDrop() ? -1 : shogi::make_square(parsed->from.rank - 1, 9 - parsed->from.file);
        const bool defenderCapturesAttacker = !isAttack && !parsed->isDrop() && pos.piece_at(toSq) > 0;

        if (isAttack && isCapturedPromotionZeroMode(pos, moveStr, *parsed, fromSq, toSq, pv, i)) {
            ++m.promotionZeroModes;
        }
        updateCausalStep(pos, *parsed, isAttack, fromSq, toSq, prevKing, i,
                         prevNonKingOut, curNonKingOut, nonKingCausalDeps);

        if (!TsumePositionOps::tryApplyUsiMove(pos, moveStr)) return std::nullopt;
        if (isAttack) {
            if (!pos.is_in_check(Color::White)) return std::nullopt;
        } else {
            if (pos.is_in_check(Color::White)) return std::nullopt;
            if (parsed->isDrop()) ++m.interpositions;
            if (defenderCapturesAttacker) ++m.sacrifices;
            const int curKing = pos.find_king(Color::White);
            if (curKing != prevKing && curKing >= 0) {
                ++m.kingMoves;
                m.kingDistance += std::abs(shogi::square_row(curKing) - shogi::square_row(prevKing))
                    + std::abs(shogi::square_col(curKing) - shogi::square_col(prevKing));
                kingSquares.insert(curKing);
                prevKing = curKing;
            }
            prevNonKingOut = curNonKingOut;
        }
    }

    if (pos.side_to_move() != Color::White || !pos.is_in_check(Color::White) || pos.has_legal_move()) {
        return std::nullopt;
    }

    const int attackMoves = (m.plies + 1) / 2;
    m.zeroLossMoves = std::max(0, attackMoves - m.sacrifices);
    m.sacrificeRatio = (attackMoves > 0) ? static_cast<double>(m.sacrifices) / static_cast<double>(attackMoves) : 0.0;
    m.pieceEfficiency = (m.attackPieces > 0)
        ? static_cast<double>(m.plies) / static_cast<double>(m.attackPieces)
        : 0.0;
    m.nonKingCausalRatio = (attackMoves > 1)
        ? static_cast<double>(nonKingCausalDeps) / static_cast<double>(attackMoves - 1)
        : 1.0;
    m.terminalKingSq = pos.find_king(Color::White);
    m.distinctKingSquares = static_cast<int>(kingSquares.size());
    for (int kind = 1; kind <= 7; ++kind) {
        m.surplusCount += pos.hand_count(Color::Black, static_cast<PieceType>(kind));
    }
    return m;
}

std::optional<ComplexityMetrics> analyzeComplexity(const QString& sfen, const QStringList& pv)
{
    if (pv.isEmpty() || pv.size() % 2 == 0 || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) {
        return std::nullopt;
    }
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return std::nullopt;
    return analyzeComplexity(pos, pv);
}

std::optional<ComplexityMetrics> analyzeComplexity(const shogi::Position& startPos, const QStringList& pv)
{
    const int initialKing = validateStartPosition(startPos, pv);
    if (initialKing < 0) return std::nullopt;
    shogi::Position pos = startPos;

    const int nPlies = static_cast<int>(pv.size());
    ComplexityMetrics out;
    out.positionMdlBits = computePositionMdlBits(pos);
    std::vector<std::string> relTokens;
    relTokens.reserve(static_cast<std::size_t>(nPlies));

    int prevKing = initialKing;
    CausalMask prevNonKingOut;
    CausalMask curNonKingOut;
    int nonKingCausalDeps = 0;

    for (int i = 0; i < nPlies; ++i) {
        const QString& moveStr = pv.at(i);
        const bool isAttack = (i % 2 == 0);
        const std::optional<UsiMove> parsed = UsiMove::parse(moveStr);
        if (!parsed) return std::nullopt;
        relTokens.push_back(encodeRelativeToken(moveStr, *parsed, prevKing));
        const int toSq = shogi::make_square(parsed->to.rank - 1, 9 - parsed->to.file);
        const int fromSq = parsed->isDrop() ? -1 : shogi::make_square(parsed->from.rank - 1, 9 - parsed->from.file);

        updateCausalStep(pos, *parsed, isAttack, fromSq, toSq, prevKing, i,
                         prevNonKingOut, curNonKingOut, nonKingCausalDeps);

        if (!TsumePositionOps::tryApplyUsiMove(pos, moveStr)) return std::nullopt;
        if (isAttack) {
            if (!pos.is_in_check(Color::White)) return std::nullopt;
        } else {
            if (pos.is_in_check(Color::White)) return std::nullopt;
            const int curKing = pos.find_king(Color::White);
            if (curKing != prevKing && curKing >= 0) prevKing = curKing;
            prevNonKingOut = curNonKingOut;
        }
    }

    if (pos.side_to_move() != Color::White || !pos.is_in_check(Color::White) || pos.has_legal_move()) {
        return std::nullopt;
    }

    const int attackMoves = (nPlies + 1) / 2;
    const double nonKingCausalRatio = (attackMoves > 1)
        ? static_cast<double>(nonKingCausalDeps) / static_cast<double>(attackMoves - 1)
        : 1.0;
    out.logicalDepthIndex = computeLogicalDepthIndex(relTokens, nPlies, nonKingCausalRatio, out.positionMdlBits);
    return out;
}

int collectiveVariableBin(const Metrics& metrics)
{
    // 軸1: 開始局面の玉の筋ゾーン（右1-3筋 / 中央4-5筋 / 左6-9筋）
    int fileBucket = 1;
    if (metrics.initialKingFile >= 1 && metrics.initialKingFile <= 3) fileBucket = 0;
    else if (metrics.initialKingFile >= 6 && metrics.initialKingFile <= 9) fileBucket = 2;

    // 軸2: 捨て駒率帯（低 <0.30 / 中 0.30..0.50 / 高 >=0.50）
    int sacBucket = 1;
    if (metrics.sacrificeRatio < 0.30) sacBucket = 0;
    else if (metrics.sacrificeRatio >= 0.50) sacBucket = 2;

    // 軸3: 攻方駒効率帯（疎 >=4.0 / 標準 2.8..4.0 / 過密 <2.8）
    const double eff = metrics.pieceEfficiency > 0.0
        ? metrics.pieceEfficiency
        : (metrics.attackPieces > 0 ? static_cast<double>(metrics.plies) / static_cast<double>(metrics.attackPieces) : 0.0);
    int effBucket = 1;
    if (eff >= 4.0) effBucket = 0;
    else if (eff < 2.8) effBucket = 2;

    return fileBucket * 9 + sacBucket * 3 + effBucket;
}

double expansionPenalty(int expansionCount)
{
    return std::log1p(static_cast<double>(std::max(0, expansionCount))) * 12.0;
}

double scoreNode(const Metrics& metrics, const ScoreOptions& options)
{
    // 1. 手数の進捗が最優先（目標に近づくほど高評価、超過も接尾辞切り出しで有用）
    const int cappedPlies = std::min(metrics.plies, options.targetMoves);
    double score = static_cast<double>(cappedPlies) * 14.0;

    // 2. 駒余りなしを強く優遇（厳密条件を満たす系統を育てる）
    if (metrics.surplusCount == 0) {
        score += options.strictNoSurplus ? 35.0 : 12.0;
    } else {
        score -= static_cast<double>(metrics.surplusCount) * (options.strictNoSurplus ? 22.0 : 6.0);
    }

    // 2b. 最終手一意を強く優遇（最終手余詰の系統を育てても厳密証明で棄却されるため）
    if (options.strictFinalMove) {
        if (metrics.finalImmediateMates == 1) score += 25.0;
        else if (metrics.finalImmediateMates > 1) score -= 55.0;
    }

    // 3. 初手一意ボーナス
    if (options.firstMoveUnique) score += 20.0;

    // 4. 長手数になりやすい構造特徴（案B：玉の広がり・捨駒/ゼロロス・合駒）
    score += std::min(metrics.distinctKingSquares, 25) * 2.2;
    score += std::min(metrics.kingDistance, 60) * 0.6;
    if (options.preferZeroLoss) {
        const int attackMoves = (metrics.plies + 1) / 2;
        const int zeroLoss = (metrics.zeroLossMoves > 0 || metrics.sacrifices == 0)
            ? std::max(0, attackMoves - metrics.sacrifices)
            : metrics.zeroLossMoves;
        score += std::min(zeroLoss, 35) * 3.0;
        if (metrics.plies >= 7 && metrics.sacrificeRatio > 0.35) {
            score -= (metrics.sacrificeRatio - 0.35) * 45.0;
        }
    } else {
        score += std::min(metrics.sacrifices, 20) * 2.5;
        if (metrics.plies >= 15 && metrics.sacrificeRatio > 0.50) {
            score -= (metrics.sacrificeRatio - 0.50) * 20.0;
        }
    }
    score += std::min(metrics.interpositions, 20) * 2.0;

    // 5. 盤上の過密ペナルティ（手数に対して駒が多すぎると余詰爆発・探索低速化しやすい）
    const int idealTotal = options.preferZeroLoss
        ? std::clamp(3 + metrics.plies / 4, 4, 20)
        : std::clamp(4 + metrics.plies / 3, 5, 24);
    const int actualTotal = metrics.attackPieces + metrics.defendBoardPieces;
    if (actualTotal > idealTotal) {
        score -= static_cast<double>(actualTotal - idealTotal) * (options.preferZeroLoss ? 2.2 : 1.4);
    }

    // 5b. ゼロモード罰則・非玉因果鎖・臨界駒効率（合流型余詰の抑止と臨界バックボーン維持）
    if (metrics.promotionZeroModes > 0) {
        score -= static_cast<double>(metrics.promotionZeroModes) * 28.0;
    }
    if (metrics.plies >= 3) {
        score += std::clamp(metrics.nonKingCausalRatio, 0.0, 1.0) * 24.0;
    }
    if (metrics.plies >= 5 && metrics.attackPieces > 0) {
        const double efficiency = static_cast<double>(cappedPlies) / static_cast<double>(metrics.attackPieces);
        if (options.preferZeroLoss) {
            score += std::min(efficiency, 7.0) * 11.0;
            if (efficiency >= 4.0) score += 10.0;
        } else {
            score += std::min(efficiency, 6.0) * 6.0;
        }
    }

    // 6. 展開回数ペナルティ（行き詰まった枝に固執せず自動バックトラック）
    score -= expansionPenalty(options.expansionCount);
    return score;
}

QString structuralSignature(int kingFile, int kingRank, const QStringList& pv)
{
    const int kr = (kingRank >= 1 && kingRank <= 9) ? (kingRank - 1) : -1;
    const int kc = (kingFile >= 1 && kingFile <= 9) ? (9 - kingFile) : -1;

    // 玉の領域（3x3ブロック）と先頭最大4手の座標・駒種で系統をまとめる
    const int blockR = kr >= 0 ? kr / 3 : -1;
    const int blockC = kc >= 0 ? kc / 3 : -1;
    QString sig = QStringLiteral("k%1%2|p%3|").arg(blockR).arg(blockC).arg(pv.size());
    const int prefix = std::min<int>(static_cast<int>(pv.size()), 4);
    for (int i = 0; i < prefix; ++i) {
        if (i > 0) sig += QLatin1Char(',');
        sig += pv.at(i);
    }
    return sig;
}

QString structuralSignature(const QString& sfen, const QStringList& pv)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return sfen;
    const int kingSq = pos.find_king(Color::White);
    const int kingFile = kingSq >= 0 ? (9 - shogi::square_col(kingSq)) : 0;
    const int kingRank = kingSq >= 0 ? (shogi::square_row(kingSq) + 1) : 0;
    return structuralSignature(kingFile, kingRank, pv);
}

QStringList diversityKeys(const QString& sfen, const QStringList& pv)
{
    QStringList keys;
    const int n = static_cast<int>(pv.size());
    if (n < 1 || n % 2 == 0 || n > TsumeGeneratorLimits::kMaxTargetMoves) return keys;
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return keys;
    const int initKing = pos.find_king(Color::White);
    if (initKing < 0) return keys;

    auto canonicalKey = [](const QStringList& moves, int originFile, int originRank) -> std::optional<QString> {
        std::vector<RelativeMoveTuple> normal;
        std::vector<RelativeMoveTuple> mirrored;
        if (!buildRelativeTuples(moves, originFile, originRank, 1, normal)
            || !buildRelativeTuples(moves, originFile, originRank, -1, mirrored)) {
            return std::nullopt;
        }
        return formatTupleList(normal < mirrored ? normal : mirrored);
    };

    const int kf = 9 - shogi::square_col(initKing);
    const int kr = shogi::square_row(initKing);
    const QStringList prefixMoves = pv.mid(0, n - 1);
    const auto relPrefix = canonicalKey(prefixMoves, kf, kr);
    const auto absPrefix = canonicalKey(prefixMoves, 5, 0);
    if (!relPrefix || !absPrefix) return keys;
    keys.append(QStringLiteral("%1|P|").arg(n) + *relPrefix);
    keys.append(QStringLiteral("%1|A|").arg(n) + *absPrefix);

    if (n >= 9) {
        shogi::Position after2 = pos;
        if (TsumePositionOps::tryApplyUsiMove(after2, pv.at(0)) && TsumePositionOps::tryApplyUsiMove(after2, pv.at(1))) {
            const int k2 = after2.find_king(Color::White);
            if (k2 >= 0) {
                const int k2f = 9 - shogi::square_col(k2);
                const int k2r = shogi::square_row(k2);
                const QStringList coreMoves = pv.mid(2, n - 3);
                std::vector<RelativeMoveTuple> t1;
                std::vector<RelativeMoveTuple> t2;
                if (buildRelativeTuples(coreMoves, k2f, k2r, 1, t1)
                    && buildRelativeTuples(coreMoves, k2f, k2r, -1, t2)
                    && t1.size() == t2.size()) {
                    // 左右の向きは、伏せた手順の小さいほうにそろえる
                    const MaskedComparison compare(t1, t2);
                    const MaskedLineHashes hashes1(t1);
                    const MaskedLineHashes hashes2(t2);
                    for (std::size_t i = 0; i < t1.size(); ++i) {
                        const MaskedLineHashes& hashes = compare.less(i) ? hashes1 : hashes2;
                        keys.append(QStringLiteral("%1|C%2|").arg(n).arg(i) + hashes.key(i));
                    }
                }
            }
        }
    }
    return keys;
}

} // namespace TsumeLineMetrics
