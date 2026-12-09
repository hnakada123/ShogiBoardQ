/// @file tsumefirstmovecheck.cpp
/// @brief 成長中の候補局面の、軽い初手余詰の検査の実装

#include "tsumefirstmovecheck.h"

#include "tsumelocalsolver.h"
#include "tsumepositionops.h"

#include <position.h>

#include <algorithm>
#include <utility>
#include <vector>

TsumeFirstMoveCheck::TsumeFirstMoveCheck(const QString& sfen, const QStringList& pv,
                                         const TsumeLineMetrics::Metrics& metrics, bool fromRepair)
    : m_sfen(sfen)
    , m_mainPv(pv)
    , m_metrics(metrics)
    , m_fromRepair(fromRepair)
{
}

std::optional<TsumeFirstMoveCheck> TsumeFirstMoveCheck::begin(const QString& sfen, const QStringList& pv,
                                                              const TsumeLineMetrics::Metrics& metrics,
                                                              bool fromRepair, TsumeLocalSolver* solver,
                                                              const std::atomic_bool* stop)
{
    if (pv.isEmpty()) return std::nullopt;
    TsumeFirstMoveCheck check(sfen, pv, metrics, fromRepair);

    // まずローカル内蔵探索（61手以下は反復深化・63手超は軽量 df-pn）で瞬時に明白な初手余詰を検出
    const std::atomic_bool localStop{false};
    const std::atomic_bool& stopFlag = stop ? *stop : localStop;
    const int budgetMs = metrics.plies <= 15 ? 6 : 4;
    QString quickCook;
    if (solver) {
        quickCook = solver->quickCookCheck(sfen, pv.first(), metrics.plies, budgetMs, stopFlag);
    } else {
        TsumeLocalSolver localSolver;
        quickCook = localSolver.quickCookCheck(sfen, pv.first(), metrics.plies, budgetMs, stopFlag);
    }
    if (!quickCook.isEmpty()) {
        check.m_verdict = Verdict{false, quickCook};
        return check;
    }

    // 15手以下の成長足場はローカル Hayanagi の初手余詰検査だけで十分（外部エンジン問い合わせを温存）
    if (metrics.plies <= 15) {
        check.m_verdict = Verdict{true, QString()};
        return check;
    }

    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return std::nullopt;

    check.m_maxQueries = std::clamp(24 + metrics.plies / 2, 24, 80);
    for (const auto& move : pos.generate_checking_moves()) {
        const QString usi = QString::fromStdString(pos.move_to_usi(move));
        if (usi == pv.first()) continue;
        shogi::MoveUndo undo;
        pos.make_move(move, undo);
        const bool immediateMate = !pos.has_legal_move();
        pos.unmake_move(move, undo);
        if (immediateMate) {
            // 別の即詰がある＝即座に初手余詰確定
            check.m_verdict = Verdict{false, usi};
            return check;
        }
        check.m_altMoves.append(usi);
    }
    return check;
}

bool TsumeFirstMoveCheck::expandDefenses()
{
    shogi::Position pos;
    if (!pos.set_sfen(m_sfen.toStdString(), true)
        || !TsumePositionOps::tryApplyUsiMove(pos, m_altMoves.at(m_altMoveIndex))) {
        return false;
    }
    const auto legals = pos.generate_legal_moves();
    std::vector<std::pair<int, QString>> ordered;
    ordered.reserve(legals.size());
    for (const auto& def : legals) {
        const int prio = TsumePositionOps::defenseRefutationPriority(pos, def);
        shogi::MoveUndo undo;
        pos.make_move(def, undo);
        // 1手詰の応手は反駁にならないので外部に聞く必要がない
        const bool mateIn1 = TsumePositionOps::hasImmediateMate(pos);
        const QString afterSfen = mateIn1 ? QString() : TsumePositionOps::toSfenMoveOne(pos);
        pos.unmake_move(def, undo);
        if (!mateIn1) ordered.push_back({prio, afterSfen});
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& item : ordered) m_defenses.append(item.second);
    return true;
}

std::optional<QString> TsumeFirstMoveCheck::nextQuery(const CacheLookup& cached)
{
    while (!m_verdict) {
        if (m_altMoveIndex >= m_altMoves.size()) {
            m_verdict = Verdict{!m_anyMoveUnresolved, QString()};
            break;
        }

        // 現在の別攻手の応手リストがまだ無ければ展開する
        if (m_defenses.isEmpty() && m_defenseIndex == 0) {
            m_currentMoveUnresolved = false;
            if (!expandDefenses()) {
                m_anyMoveUnresolved = true;
                ++m_altMoveIndex;
                continue;
            }
            if (m_defenses.isEmpty()) {
                // 全応手が1手詰＝確実に詰む別初手（初手余詰！）
                m_verdict = Verdict{false, m_altMoves.at(m_altMoveIndex)};
                break;
            }
        }

        if (m_defenseIndex >= m_defenses.size()) {
            if (!m_currentMoveUnresolved) {
                // 全応手が詰むことが確認できた＝初手余詰確定
                m_verdict = Verdict{false, m_altMoves.at(m_altMoveIndex)};
                break;
            }
            // 未解決が残ったので次へ
            m_anyMoveUnresolved = true;
            m_currentMoveUnresolved = false;
            m_defenses.clear();
            m_defenseIndex = 0;
            ++m_altMoveIndex;
            continue;
        }

        const QString defSfen = m_defenses.at(m_defenseIndex);
        if (const MateAnswer* answer = cached(defSfen)) {
            submit(*answer);
            continue;
        }

        if (m_queriesUsed >= m_maxQueries) {
            // 成長段階の軽量チェック上限に達したら未確定としてビームに委ねる
            m_verdict = Verdict{false, QString()};
            break;
        }

        ++m_queriesUsed;
        return defSfen;
    }
    return std::nullopt;
}

void TsumeFirstMoveCheck::submit(const MateAnswer& answer)
{
    if (answer.kind == MateAnswer::Kind::NoMate) {
        // この別攻手には逃れがある（不詰確定）→ 次の別攻手へ
        m_currentMoveUnresolved = false;
        m_defenses.clear();
        m_defenseIndex = 0;
        ++m_altMoveIndex;
        return;
    }
    if (answer.kind == MateAnswer::Kind::Unknown || answer.kind == MateAnswer::Kind::Unsupported
        || answer.kind == MateAnswer::Kind::TooLong) {
        m_currentMoveUnresolved = true;
    }
    ++m_defenseIndex;
}
