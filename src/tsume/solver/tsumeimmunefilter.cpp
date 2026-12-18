/// @file tsumeimmunefilter.cpp
/// @brief 自然免疫（数学的健全な局所合流余詰検出）と獲得免疫（余詰エピトープ抗体ライブラリ）の実装

#include "tsumeimmunefilter.h"

#include "piecerules.h"
#include "tsumegeneratorlimits.h"
#include "tsumepositionops.h"
#include "usimove.h"

#include <position.h>
#include <types.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace TsumeImmuneFilter {
namespace {

using shogi::Color;
using shogi::Move;
using shogi::PieceType;
using shogi::Position;

constexpr char kHexDigits[] = "0123456789abcdef";

int hexNibble(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

void appendHexByte(std::string& out, std::uint8_t b)
{
    out.push_back(kHexDigits[(b >> 4) & 0x0F]);
    out.push_back(kHexDigits[b & 0x0F]);
}

bool decodeHexByte(const std::string& s, std::size_t pos, std::uint8_t& out)
{
    if (pos + 1 >= s.size()) return false;
    const int hi = hexNibble(s[pos]);
    const int lo = hexNibble(s[pos + 1]);
    if (hi < 0 || lo < 0) return false;
    out = static_cast<std::uint8_t>((hi << 4) | lo);
    return true;
}

AttackerHand handFromPosition(const Position& pos, Color side = Color::Black) noexcept
{
    AttackerHand hand;
    for (int k = 0; k < AttackerHand::kKinds; ++k) {
        hand.set(k, pos.hand_count(side, static_cast<PieceType>(k + 1)));
    }
    return hand;
}

std::string extractBoardSfen(const Position& pos)
{
    const std::string full = pos.to_sfen_without_ply();
    const std::size_t sp = full.find(' ');
    return (sp == std::string::npos) ? full : full.substr(0, sp);
}

using PvBoardMap = std::unordered_map<std::uint64_t, std::vector<std::pair<int, AttackerHand>>>;

bool dominatesFuturePv(const PvBoardMap& pvMap, const Position& pos, int minPly)
{
    if (pos.side_to_move() != Color::Black) return false;
    const auto it = pvMap.find(pos.board_key());
    if (it == pvMap.end()) return false;
    const AttackerHand hand = handFromPosition(pos);
    for (const auto& [plyIdx, reqHand] : it->second) {
        if (plyIdx >= minPly && hand.covers(reqHand)) return true;
    }
    return false;
}

bool checkTwoPlyConfluence(const std::vector<Position>& afterDefs1, const std::string& mainUsi,
                           const Move& altMove, int minFuturePly, const PvBoardMap& pvMap)
{
    for (const Position& r1 : afterDefs1) {
        if (dominatesFuturePv(pvMap, r1, minFuturePly) || TsumePositionOps::hasImmediateMate(r1)) {
            continue;
        }
        bool r1Confluent = false;
        const auto r1Checks = r1.generate_checking_moves();
        std::vector<Move> followChecks;
        followChecks.reserve(8);
        for (const Move& cm : r1Checks) {
            const std::string usi = r1.move_to_usi(cm);
            if (usi == mainUsi || (!cm.drop && cm.from == altMove.to)) {
                followChecks.push_back(cm);
            }
        }
        if (followChecks.empty() && r1Checks.size() <= 4) {
            followChecks = r1Checks;
        }
        for (const Move& a2 : followChecks) {
            Position q2 = r1;
            shogi::MoveUndo undoA2;
            q2.make_move(a2, undoA2);
            const auto defs2 = q2.generate_legal_moves();
            if (defs2.empty()) {
                r1Confluent = true;
                break;
            }
            bool allD2 = true;
            for (const Move& d2 : defs2) {
                shogi::MoveUndo undoD2;
                q2.make_move(d2, undoD2);
                const bool dominates = dominatesFuturePv(pvMap, q2, minFuturePly);
                q2.unmake_move(d2, undoD2);
                if (!dominates) {
                    allD2 = false;
                    break;
                }
            }
            if (allD2) {
                r1Confluent = true;
                break;
            }
        }
        if (!r1Confluent) return false;
    }
    return true;
}

} // namespace

ConfluenceCook detectSoundConfluence(const QString& sfen, const QStringList& pv,
                                     bool checkTwoPly, bool allowFinalMoveAlternatives)
{
    ConfluenceCook result;
    const int nPlies = static_cast<int>(pv.size());
    if (nPlies < 3 || nPlies % 2 == 0 || nPlies > TsumeGeneratorLimits::kMaxTargetMoves) {
        return result;
    }

    Position start;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, start)) return result;
    if (start.side_to_move() != Color::Black || start.is_in_check(Color::White)) return result;

    std::vector<Position> states;
    states.reserve(static_cast<std::size_t>(nPlies + 1));
    states.push_back(start);

    PvBoardMap pvBoardMap;
    Position cur = start;
    for (int i = 0; i < nPlies; ++i) {
        if (i % 2 == 0) {
            pvBoardMap[cur.board_key()].push_back({i, handFromPosition(cur)});
        }
        if (!TsumePositionOps::tryApplyUsiMove(cur, pv.at(i))) return result;
        states.push_back(cur);
    }

    const int maxPly = allowFinalMoveAlternatives ? (nPlies - 1) : nPlies;
    for (int k = 0; k < maxPly; k += 2) {
        const Position& pK = states[static_cast<std::size_t>(k)];
        const std::string mainUsi = pv.at(k).toStdString();
        for (const Move& alt : pK.generate_checking_moves()) {
            const std::string altUsi = pK.move_to_usi(alt);
            if (altUsi == mainUsi) continue;

            Position q1 = pK;
            shogi::MoveUndo undoAlt;
            q1.make_move(alt, undoAlt);
            const auto defs1 = q1.generate_legal_moves();
            if (defs1.empty()) {
                return ConfluenceCook::atPly(k, pv.at(k), QString::fromStdString(altUsi), {}, false);
            }

            bool allOnePly = true;
            std::vector<Position> afterDefs1;
            afterDefs1.reserve(defs1.size());
            for (const Move& d1 : defs1) {
                Position r1 = q1;
                shogi::MoveUndo undoD1;
                r1.make_move(d1, undoD1);
                if (!dominatesFuturePv(pvBoardMap, r1, k + 2)) {
                    allOnePly = false;
                }
                afterDefs1.push_back(std::move(r1));
            }
            if (allOnePly) {
                return ConfluenceCook::atPly(k, pv.at(k), QString::fromStdString(altUsi), {}, false);
            }
            if (checkTwoPly && k + 2 < nPlies && afterDefs1.size() <= 6
                && checkTwoPlyConfluence(afterDefs1, mainUsi, alt, k + 2, pvBoardMap)) {
                return ConfluenceCook::atPly(k, pv.at(k), QString::fromStdString(altUsi), {}, true);
            }
        }
    }
    return result;
}

EpitopeLibrary::EpitopeLibrary(int maxEpitopes)
    : m_maxEpitopes(std::max(1, maxEpitopes))
{
}

void EpitopeLibrary::clear()
{
    m_byBoardKey.clear();
    m_count = 0;
}

bool EpitopeLibrary::isLegalCheck(const Position& pos, const std::string& usi)
{
    Position tmp = pos;
    return TsumePositionOps::tryApplyUsiMove(tmp, usi) && tmp.is_in_check(Color::White);
}

QString EpitopeLibrary::formatToken(const std::string& boardSfen, const AttackerHand& reqHand,
                                    const std::string& moveA, const std::string& moveB)
{
    std::string handHex;
    handHex.reserve(14);
    for (int k = 0; k < AttackerHand::kKinds; ++k) {
        appendHexByte(handHex, static_cast<std::uint8_t>(reqHand.count(k)));
    }
    std::string out = boardSfen;
    out.push_back('|');
    out += handHex;
    out.push_back('|');
    out += moveA;
    out.push_back('|');
    out += moveB;
    return QString::fromStdString(out);
}

bool EpitopeLibrary::insertEntry(std::uint64_t boardKey, const std::string& boardSfen, const AttackerHand& reqHand,
                                 const std::string& moveA, const std::string& moveB)
{
    if (m_count >= m_maxEpitopes || boardSfen.empty() || moveA.empty() || moveB.empty() || moveA == moveB) {
        return false;
    }
    auto& entries = m_byBoardKey[boardKey];
    for (Entry& e : entries) {
        if (e.boardSfen == boardSfen && e.moveA == moveA && e.moveB == moveB) {
            if (reqHand.covers(e.reqHand)) return false; // 既存のより強い抗体に包含される
            if (e.reqHand.covers(reqHand)) {
                e.reqHand = reqHand; // より強い（少ない持駒条件の）抗体で上書き
                return true;
            }
        }
    }
    entries.push_back(Entry{boardSfen, reqHand, moveA, moveB});
    ++m_count;
    return true;
}

QString EpitopeLibrary::learn(const Position& cookPos, const QString& mainMove, const QString& cookMove)
{
    if (cookPos.side_to_move() != Color::Black || mainMove.isEmpty() || cookMove.isEmpty() || mainMove == cookMove) {
        return {};
    }
    const std::string boardSfen = extractBoardSfen(cookPos);
    if (boardSfen.empty()) return {};
    std::string a = mainMove.toStdString();
    std::string b = cookMove.toStdString();
    if (a > b) std::swap(a, b);
    const AttackerHand hand = handFromPosition(cookPos);
    if (!insertEntry(cookPos.board_key(), boardSfen, hand, a, b)) return {};
    return formatToken(boardSfen, hand, a, b);
}

QString EpitopeLibrary::learnFromLine(const QString& startSfen, const QStringList& cookPath,
                                      const QString& mainMove, const QString& cookMove)
{
    if (mainMove.isEmpty() || cookMove.isEmpty() || cookPath.size() % 2 != 0
        || cookPath.size() > TsumeGeneratorLimits::kMaxTargetMoves) {
        return {};
    }
    Position pos;
    if (!TsumePositionOps::loadSingleKingProblem(startSfen, pos)) return {};
    for (const QString& mv : cookPath) {
        if (!TsumePositionOps::tryApplyUsiMove(pos, mv)) return {};
    }
    return learn(pos, mainMove, cookMove);
}

std::optional<EpitopeLibrary::ParsedToken> EpitopeLibrary::parseToken(const QString& token)
{
    const QStringList parts = token.trimmed().split(QLatin1Char('|'));
    if (parts.size() != 4) return std::nullopt;
    const QString boardPart = parts.at(0);
    const std::string handHex = parts.at(1).toStdString();
    QString mvA = parts.at(2);
    QString mvB = parts.at(3);
    if (boardPart.isEmpty() || boardPart.size() > 140 || boardPart.contains(QLatin1Char(' '))) {
        return std::nullopt;
    }
    Position boardCheck;
    if (!TsumePositionOps::loadSingleKingProblem(boardPart + QStringLiteral(" b - 1"), boardCheck)) {
        return std::nullopt;
    }
    if (handHex.size() != 14) return std::nullopt;
    AttackerHand reqHand;
    for (int k = 0; k < AttackerHand::kKinds; ++k) {
        std::uint8_t v = 0;
        const int maxHand = PieceRules::setCount(static_cast<PieceKind>(k));
        if (!decodeHexByte(handHex, static_cast<std::size_t>(k * 2), v) || v > maxHand) {
            return std::nullopt;
        }
        reqHand.set(k, v);
    }
    if (!UsiMove::parse(mvA) || !UsiMove::parse(mvB) || mvA == mvB) return std::nullopt;
    if (mvA > mvB) std::swap(mvA, mvB);
    return ParsedToken{boardCheck.board_key(), extractBoardSfen(boardCheck), reqHand, std::move(mvA), std::move(mvB)};
}

bool EpitopeLibrary::addSerialized(const QString& token)
{
    const std::optional<ParsedToken> parsed = parseToken(token);
    if (!parsed) return false;
    return insertEntry(parsed->boardKey, parsed->boardSfen, parsed->reqHand,
                       parsed->moveA.toStdString(), parsed->moveB.toStdString());
}

bool EpitopeLibrary::matchesPosition(const Position& pos) const
{
    if (m_byBoardKey.empty() || pos.side_to_move() != Color::Black) return false;
    const auto it = m_byBoardKey.find(pos.board_key());
    if (it == m_byBoardKey.end()) return false;
    const AttackerHand hand = handFromPosition(pos);
    const std::string curBoard = extractBoardSfen(pos);
    for (const Entry& e : it->second) {
        if (e.boardSfen == curBoard && hand.covers(e.reqHand)
            && isLegalCheck(pos, e.moveA) && isLegalCheck(pos, e.moveB)) {
            return true;
        }
    }
    return false;
}

bool EpitopeLibrary::matchesLine(const QString& sfen, const QStringList& pv, bool allowFinalMoveAlternatives) const
{
    if (m_byBoardKey.empty() || pv.isEmpty() || pv.size() > TsumeGeneratorLimits::kMaxTargetMoves) return false;
    Position cur;
    if (!TsumePositionOps::loadSingleKingProblem(sfen, cur)) return false;
    const qsizetype limit = allowFinalMoveAlternatives ? (pv.size() - 1) : pv.size();
    for (qsizetype i = 0; i < limit; ++i) {
        if (cur.side_to_move() == Color::Black && matchesPosition(cur)) return true;
        if (!TsumePositionOps::tryApplyUsiMove(cur, pv.at(i))) break;
    }
    return false;
}

QStringList EpitopeLibrary::exportSerialized(int maxCount) const
{
    QStringList out;
    if (maxCount <= 0) return out;
    out.reserve(std::min(m_count, maxCount));
    for (const auto& [boardKey, entries] : m_byBoardKey) {
        Q_UNUSED(boardKey)
        for (const Entry& e : entries) {
            out.append(formatToken(e.boardSfen, e.reqHand, e.moveA, e.moveB));
            if (out.size() >= maxCount) return out;
        }
    }
    return out;
}

} // namespace TsumeImmuneFilter
