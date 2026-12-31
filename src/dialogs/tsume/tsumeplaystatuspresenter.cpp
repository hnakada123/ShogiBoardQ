/// @file tsumeplaystatuspresenter.cpp
/// @brief 詰将棋対局画面向け表示文言整形プレゼンタの実装

#include "tsumeplaystatuspresenter.h"

#include "tsumecollection.h"
#include "tsumehint.h"
#include "tsumeplaycoordinator.h"
#include "tsumeprogressrepository.h"
#include "usimove.h"

#include <algorithm>
#include <QCoreApplication>

#include <optional>

namespace TsumePlayStatusPresenter {

QString hintStatusText(const TsumePlayCoordinator& coordinator)
{
    const TsumeHint* hint = coordinator.hint();
    switch (hint->state()) {
    case TsumeHint::State::Idle:
        return {};
    case TsumeHint::State::Searching:
        return QLatin1Char('\n') + QCoreApplication::translate("TsumeHintControl", "ヒントを探しています…");
    case TsumeHint::State::Shown: {
        const std::optional<UsiMove> move = UsiMove::parse(hint->move());
        return QLatin1Char('\n') + (move && move->isDrop()
            ? QCoreApplication::translate("TsumeHintControl", "ヒント: 光っている持ち駒を打ちます。")
            : QCoreApplication::translate("TsumeHintControl", "ヒント: 光っている駒を動かします。"));
    }
    case TsumeHint::State::Failed: {
        QString text = QLatin1Char('\n')
            + QCoreApplication::translate(
                  "TsumeHintControl",
                  "ヒントを見つけられませんでした。判定時間を増やして、もう一度「ヒント」を押してください。");
        if (!hint->detail().isEmpty()) text += QLatin1Char('\n') + hint->detail();
        return text;
    }
    }
    return {};
}

QString headerText(const TsumePlayCoordinator& coordinator)
{
    if (coordinator.totalPlies() > 0) {
        return QCoreApplication::translate("TsumePlayDialog", "第%1問 — %2手詰 ／ 玉方: コンピューター")
            .arg(coordinator.problemNumber())
            .arg(coordinator.totalPlies());
    }
    if (coordinator.problemNumber() > 0) {
        return QCoreApplication::translate("TsumePlayDialog", "第%1問 — 詰み手数を確認しています…")
            .arg(coordinator.problemNumber());
    }
    return {};
}

QString playerName(const TsumePlayCoordinator& coordinator, Turn side)
{
    const bool attacker = (side == Turn::Black) == coordinator.session()->attackerIsBlack();
    return attacker ? QCoreApplication::translate("TsumePlayDialog", "あなた")
                    : QCoreApplication::translate("TsumePlayDialog", "コンピューター");
}

QString historyText(const TsumePlayCoordinator& coordinator)
{
    TsumeProgressRepository* repository = coordinator.repository();
    const QString& sfen = coordinator.problem().sfen;
    if (!repository || sfen.isEmpty()) return {};
    const auto progress = repository->progress(TsumeCollection::positionId(sfen));
    if (!repository->error().isEmpty()) {
        return QCoreApplication::translate("TsumePlayDialog", "履歴を保存できません: %1").arg(repository->error());
    }
    return progress.text();
}

QString formatOutcomeMessage(const TsumePlayCoordinator& coordinator,
                             TsumeGameSession::Outcome outcome, int remaining)
{
    using Outcome = TsumeGameSession::Outcome;
    switch (outcome) {
    case Outcome::Solved:
        return QCoreApplication::translate("TsumePlayDialog", "正解です。%1で詰ませました！")
            .arg(durationText(static_cast<int>(std::max<qint64>(1000, coordinator.session()->solvedMs()) / 1000)));
    case Outcome::NoMate:
        return QCoreApplication::translate("TsumePlayDialog", "この応手で詰みを防がれました。王手を続けても詰みません。");
    case Outcome::TooLong:
        return QCoreApplication::translate(
                   "TsumePlayDialog", "この応手により、残り%1手以内では詰みません。一手戻して考え直してください。")
            .arg(remaining);
    case Outcome::Inconclusive: {
        QString msg = QCoreApplication::translate(
            "TsumePlayDialog", "判定が完了していません。不正解とは判定していません。時間を増やして再判定してください。");
        if (!coordinator.session()->detail().isEmpty()) msg += QLatin1Char('\n') + coordinator.session()->detail();
        return msg;
    }
    case Outcome::InvalidProblem:
        return QCoreApplication::translate("TsumePlayDialog", "この局面は王手の連続で詰ませられません。別の問題を選んでください。");
    }
    return {};
}

QString gameStatusText(const TsumePlayCoordinator& coordinator)
{
    using State = TsumeGameSession::State;
    const TsumeGameSession* session = coordinator.session();
    switch (session->state()) {
    case State::Ready:
        if (coordinator.moveRejected()) {
            return QCoreApplication::translate(
                "TsumePlayDialog", "王手になる合法手を指してください。二歩・打ち歩詰め・自玉の王手放置はできません。");
        }
        return QCoreApplication::translate("TsumePlayDialog", "あなたの手番です。残り%1手以内で詰ませてください。")
                   .arg(session->remainingPlies()) + hintStatusText(coordinator);
    case State::Thinking:
        return QCoreApplication::translate("TsumePlayDialog", "詰みと玉方の応手を確認しています…");
    case State::Paused:
        if (const auto outcome = coordinator.lastOutcome()) {
            return formatOutcomeMessage(coordinator, *outcome, coordinator.lastOutcomeRemaining());
        }
        return QCoreApplication::translate(
            "TsumePlayDialog", "判定を中断しました。判定時間を増やして「再判定」するか、一手戻してください。");
    case State::Solved:
    case State::Failed:
        if (const auto outcome = coordinator.lastOutcome()) {
            return formatOutcomeMessage(coordinator, *outcome, coordinator.lastOutcomeRemaining());
        }
        return {};
    case State::Empty:
        return {};
    }
    return {};
}

QString durationText(int seconds)
{
    return seconds < 60
        ? QCoreApplication::translate("TsumePlayDialog", "%1秒").arg(seconds)
        : QCoreApplication::translate("TsumePlayDialog", "%1分%2秒").arg(seconds / 60).arg(seconds % 60);
}

} // namespace TsumePlayStatusPresenter
