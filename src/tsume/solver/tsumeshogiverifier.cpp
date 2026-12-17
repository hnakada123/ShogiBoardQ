#include "tsumeshogiverifier.h"

#include "tsumepositionops.h"
#include "tsumegeneratorlimits.h"

#include <position.h>
#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

struct TsumeshogiVerifier::Impl {
    struct Node {
        shogi::Position position;
        QStringList path;   ///< 根からの手順
        int remaining = 0;  ///< この局面から詰み上がりまでの手数（奇数）
    };
    /// 攻手に対する玉方の応手（遅延展開: 実際に必要なときのみ Position / path を生成する）
    struct Child {
        shogi::Move defenseMove{};   ///< 玉方の応手
        int len = 0;                 ///< エンジンが証明した応手後の詰み手数（奇数）
        std::size_t originalOrder = 0; ///< 合法手生成時の並び順（主手順選択の再現性維持用）
        int refutationPriority = 0;  ///< 反駁（不詰）を早く見つけるための優先度（小さいほど先）
    };
    /// 全応手が詰む攻手
    struct Winner {
        shogi::Move move{};
        QString usi;
        std::vector<Child> children; ///< 空なら即詰
    };
    struct Frame {
        Node node;
        std::vector<shogi::Move> moves;
        std::size_t moveIndex = 0;
        std::vector<Winner> winners;
        bool unresolved = false;
    };

    Result result;
    Options options;
    shogi::Color attacker = shogi::Color::Black;
    int target = 0;
    int visited = 0;
    std::vector<Node> nodes;
    std::optional<Frame> frame;
    bool moveActive = false;
    bool moveUnresolved = false;
    std::optional<shogi::Position> afterAttackPos;
    std::vector<Child> defenses;
    std::size_t defenseIndex = 0;
    QStringList movePath;
    std::optional<shogi::Position> request;
    // 手数なし正規化SFENをキーにする共有/所有キャッシュ（Unknown は登録しない）
    TsumeMateCache ownedCache;
    TsumeMateCache* sharedCache = nullptr;

    TsumeMateCache& activeCache() { return sharedCache ? *sharedCache : ownedCache; }
    const TsumeMateCache& activeCache() const { return sharedCache ? *sharedCache : ownedCache; }

    /// 攻手から詰み上がりまでの手数（応手のうち、いちばん長く粘るもので数える）
    static int lineLength(const Winner& winner)
    {
        int longest = -1;
        for (const auto& child : winner.children) longest = std::max(longest, child.len);
        return winner.children.empty() ? 1 : 2 + longest;
    }

    void finishMove(bool mate, bool unresolved)
    {
        frame->unresolved |= unresolved;
        if (mate) {
            // 成・不成の違いも別の攻手として数える
            frame->winners.push_back({frame->moves[frame->moveIndex], movePath.last(), std::move(defenses)});
            if (frame->winners.size() > 1) {
                // 残りの手数どおりに詰む手を作意、もう一方を余詰として返す（どちらもそうなら・どちらも違えば、先に見つけた手が作意）
                const Winner* main = &frame->winners.front();
                const Winner* cook = &frame->winners.back();
                if (lineLength(*main) != frame->node.remaining && lineLength(*cook) == frame->node.remaining) {
                    std::swap(main, cook);
                }
                result.status = Status::Multiple;
                result.mainMove = main->usi;
                result.cookMove = cook->usi;
                result.cookPly = static_cast<int>(frame->node.path.size());
                result.cookPath = frame->node.path;
            }
        }
        defenses.clear();
        afterAttackPos.reset();
        ++frame->moveIndex;
        moveActive = false;
    }

    void consume(const CacheEntry& reply)
    {
        if (reply.reply == Reply::NoMate) {
            // 玉方に1つでも逃れがあれば、この攻手は手数に関係なく不詰。
            finishMove(false, false);
            return;
        }
        if (reply.reply == Reply::Unknown) {
            moveUnresolved = true;
        } else {
            defenses[defenseIndex].len = reply.len;
        }
        ++defenseIndex;
    }

    bool validPv(const QStringList& pv) const
    {
        return request && TsumePositionOps::validateMateLine(*request, pv).valid;
    }

    /// 即詰の攻手を1つ返す（最終手の複数解を許容した終端の手順表示用）
    bool checkHand(const shogi::Position& position)
    {
        if (!options.requireNoSurplus) return true;
        ++result.checkedMatePositions;
        for (int piece = 1; piece <= 7; ++piece) {
            if (position.hand_count(attacker, static_cast<shogi::PieceType>(piece)) > 0) {
                result.status = Status::Surplus;
                return false;
            }
        }
        return true;
    }

    std::optional<std::string> immediateMate(const shogi::Position& position)
    {
        std::optional<std::string> first;
        shogi::Position probe = position;
        std::vector<shogi::Move> checks;
        probe.generate_checking_moves(checks);
        for (const auto& move : checks) {
            shogi::MoveUndo undo;
            probe.make_move(move, undo);
            const bool mated = !probe.has_legal_move();
            bool handOk = true;
            if (mated) handOk = checkHand(probe);
            probe.unmake_move(move, undo);
            if (!mated) continue;
            if (!handOk) return std::nullopt;
            if (!first) first = position.move_to_usi(move);
            if (!options.requireNoSurplus) break;
        }
        return first;
    }

    void recordPv(const QStringList& pv)
    {
        if (result.pv.isEmpty()) result.pv = pv;
    }

    void finishFrame()
    {
        Frame& current = *frame;
        if (current.unresolved) {
            result.status = Status::Unknown;
        } else if (current.winners.empty()) {
            result.status = Status::NoMate;
        } else {
            finishUniqueFrame(current);
        }
        frame.reset();
    }

    void finishUniqueFrame(Frame& current)
    {
        Winner& winner = current.winners.front();
        const int total = lineLength(winner);
        const int longest = total - 2;
        if (total != current.node.remaining) {
            // 根なら目標手数と不一致。途中ならエンジンの手数と木の手数が食い違う（判定不能）
            result.status = current.node.path.isEmpty() ? Status::WrongLength : Status::Unknown;
            return;
        }
        if (winner.children.empty()) {
            shogi::Position terminal = current.node.position;
            shogi::MoveUndo undo;
            terminal.make_move(winner.move, undo);
            if (!checkHand(terminal)) return;
            QStringList pv = current.node.path;
            pv.append(winner.usi);
            recordPv(pv);
            return;
        }
        // 最長抵抗の応手だけを主手順として検査する（同手数なら全部）。
        // 早く詰む変化での攻方の別の詰め方（変化別詰）は検査しない。
        // 反駁優先オーダリングで並び替えていても、元の合法手生成順に戻して再現性を保つ。
        std::sort(winner.children.begin(), winner.children.end(),
                  [](const Child& a, const Child& b) { return a.originalOrder < b.originalOrder; });
        shogi::Position afterWin = current.node.position;
        shogi::MoveUndo winUndo;
        afterWin.make_move(winner.move, winUndo);
        QStringList winPath = current.node.path;
        winPath.append(winner.usi);
        std::vector<Node> mainLines;
        for (const auto& child : winner.children) {
            if (child.len != longest) continue;
            if (longest == 1 && options.allowFinalMoveAlternatives) {
                if (!result.pv.isEmpty() && !options.requireNoSurplus) continue;
                shogi::MoveUndo defUndo;
                afterWin.make_move(child.defenseMove, defUndo);
                const auto mate = immediateMate(afterWin);
                afterWin.unmake_move(child.defenseMove, defUndo);
                if (!mate) {
                    if (result.status != Status::Surplus) result.status = Status::Unknown;
                    return;
                }
                QStringList pv = winPath;
                pv.append(QString::fromStdString(afterWin.move_to_usi(child.defenseMove)));
                pv.append(QString::fromStdString(*mate));
                recordPv(pv);
                continue;
            }
            QStringList childPath = winPath;
            childPath.append(QString::fromStdString(afterWin.move_to_usi(child.defenseMove)));
            shogi::Position childPos = afterWin;
            shogi::MoveUndo defUndo;
            childPos.make_move(child.defenseMove, defUndo);
            mainLines.push_back({std::move(childPos), std::move(childPath), longest});
        }
        // 生成順で先頭の変化を先に調べるため逆順に積む
        for (auto it = mainLines.rbegin(); it != mainLines.rend(); ++it) nodes.push_back(std::move(*it));
    }
};

TsumeshogiVerifier::TsumeshogiVerifier() : m_impl(std::make_unique<Impl>()) {}
TsumeshogiVerifier::~TsumeshogiVerifier() = default;

void TsumeshogiVerifier::start(const QString& sfen, int targetMoves, const Options& options)
{
    m_impl = std::make_unique<Impl>();
    auto& state = *m_impl;
    state.options = options;
    state.ownedCache.setMaxEntries(options.maxCacheEntries > 0
                                       ? static_cast<std::size_t>(options.maxCacheEntries) : 0);
    shogi::Position position;
    if (!TsumeGeneratorLimits::isTargetMoves(targetMoves)
        || !position.set_sfen(sfen.toStdString(), true)) return;
    state.attacker = position.side_to_move();
    const auto defender = shogi::opposite(state.attacker);
    if (position.find_king(defender) < 0 || position.is_in_check(defender)) return;
    state.target = targetMoves;
    state.nodes.push_back({position, {}, targetMoves});
    state.result.status = Status::Running;
}

void TsumeshogiVerifier::attachSharedCache(TsumeMateCache* cache)
{
    m_impl->sharedCache = cache;
}

QString TsumeshogiVerifier::nextPosition()
{
    auto& state = *m_impl;
    // キャッシュだけで進む場合もUIイベントループへ定期的に制御を戻す。
    int steps = 0;
    while (state.result.status == Status::Running && ++steps <= 64) {
        if (state.request) return QString::fromStdString(state.request->to_sfen());
        if (!state.frame) {
            if (state.nodes.empty()) {
                state.result.status = state.result.pv.size() == state.target
                    ? Status::Unique : Status::WrongLength;
                break;
            }
            // 資源上限は「判定不能」で終了する。唯一性の証明には使わない。
            if (++state.visited > state.options.maxVisitedNodes) {
                state.result.status = Status::Unknown;
                break;
            }
            Impl::Frame frame;
            frame.node = std::move(state.nodes.back());
            state.nodes.pop_back();
            frame.moves = frame.node.position.generate_checking_moves();
            state.frame = std::move(frame);
        }
        auto& frame = *state.frame;
        if (frame.moveIndex == frame.moves.size()) {
            state.finishFrame();
            continue;
        }
        if (!state.moveActive) {
            shogi::Position position = frame.node.position;
            const auto move = frame.moves[frame.moveIndex];
            state.movePath = frame.node.path;
            state.movePath.append(QString::fromStdString(position.move_to_usi(move)));
            shogi::MoveUndo moveUndo;
            position.make_move(move, moveUndo);
            state.defenses.clear();
            std::vector<shogi::Move> legalDefenses;
            position.generate_legal_moves(legalDefenses);
            state.defenses.reserve(legalDefenses.size());
            for (std::size_t order = 0; order < legalDefenses.size(); ++order) {
                const auto& defense = legalDefenses[order];
                const int priority = TsumePositionOps::defenseRefutationPriority(position, defense);
                state.defenses.push_back({defense, 0, order, priority});
            }
            std::stable_sort(state.defenses.begin(), state.defenses.end(),
                             [](const Impl::Child& a, const Impl::Child& b) {
                                 return a.refutationPriority < b.refutationPriority;
                             });
            state.afterAttackPos = std::move(position);
            state.defenseIndex = 0;
            state.moveUnresolved = false;
            state.moveActive = true;
        }
        if (state.defenseIndex == state.defenses.size()) {
            state.finishMove(!state.moveUnresolved, state.moveUnresolved);
            continue;
        }
        shogi::Position& afterAttack = *state.afterAttackPos;
        const shogi::Move defenseMove = state.defenses[state.defenseIndex].defenseMove;
        shogi::MoveUndo defUndo;
        afterAttack.make_move(defenseMove, defUndo);
        if (state.options.skipImmediateMateQueries && TsumePositionOps::hasImmediateMate(afterAttack)) {
            afterAttack.unmake_move(defenseMove, defUndo);
            // 1手詰が存在する応手は最短手数1が数学的に確定するため、外部問い合わせを省略できる。
            // 最長抵抗が1になった場合は finishUniqueFrame が最終手の唯一性・駒余りを改めて検査する。
            state.consume({Reply::Mate, 1});
            continue;
        }
        const TsumeMateCache& cache = state.activeCache();
        const std::string key = TsumePositionOps::cacheKey(afterAttack);
        if (const CacheEntry* found = cache.find(key)) {
            afterAttack.unmake_move(defenseMove, defUndo);
            state.consume(*found);
        } else {
            // キャッシュが一杯でも、古い登録を捨てて覚えるので、問い合わせを続ける
            state.request = afterAttack;
            afterAttack.unmake_move(defenseMove, defUndo);
        }
    }
    return {};
}

void TsumeshogiVerifier::submit(Reply reply, const QStringList& pv)
{
    auto& state = *m_impl;
    if (state.result.status != Status::Running || !state.request) return;
    if (reply == Reply::Mate && !state.validPv(pv)) reply = Reply::Unknown;
    const CacheEntry cached{reply, reply == Reply::Mate ? static_cast<int>(pv.size()) : 0};
    if (reply != Reply::Unknown) {
        state.activeCache().insert(TsumePositionOps::cacheKey(*state.request), cached);
    }
    state.request.reset();
    state.consume(cached);
}

void TsumeshogiVerifier::abort()
{
    if (m_impl->result.status == Status::Running) m_impl->result.status = Status::Unknown;
}

const TsumeshogiVerifier::Result& TsumeshogiVerifier::result() const
{
    return m_impl->result;
}
