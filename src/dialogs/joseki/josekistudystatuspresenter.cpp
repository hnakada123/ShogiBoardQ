/// @file josekistudystatuspresenter.cpp
/// @brief 定跡学習の画面に出す文の実装

#include "josekistudystatuspresenter.h"

#include "josekistudycoordinator.h"
#include "kifupresentation.h"
#include "scoretext.h"

#include <QStringList>

namespace {

// 評価値の下がり方の目安（センチポーン。詰みは comparableChange で十分に大きい値になる）
constexpr int kBadDropCp = -200;
constexpr int kDoubtfulDropCp = -80;

} // namespace

QString JosekiStudyStatusPresenter::moveLabel(const QString& beforeSfen, const QString& usiMove)
{
    return KifuPresentation::move(beforeSfen, usiMove, KifuPresentation::options(), true);
}

QString JosekiStudyStatusPresenter::goal(const JosekiStudyCoordinator& study)
{
    const JosekiStudySource* source = study.session()->source();
    const bool practical = study.origin() == JosekiStudyCoordinator::Origin::PracticalDrill;
    if (const JosekiReview::Queue* review = study.review()) {
        if (practical) {
            if (review->isFinished()) return tr("ドリル完了: すべての局面を解き直しました。");
            if (review->isAnswered()) return tr("残り %1 問。").arg(review->remaining());
            const QString context = source ? source->goalText() : QString();
            return context.isEmpty()
                ? tr("残り %1 問。この局面の最善手を盤上で指してください。").arg(review->remaining())
                : tr("残り %1 問 ／ %2").arg(review->remaining()).arg(context);
        }
        if (review->isFinished()) return tr("復習: すべての問題を終えました。");
        if (review->isAnswered()) return tr("復習: 残り %1 問。").arg(review->remaining());
        // レッスンの目標には答えの手が書かれているので出さない
        return tr("復習: 残り %1 問。この局面の定跡手を盤上で指してください。").arg(review->remaining());
    }
    return source ? tr("目標: %1").arg(source->goalText()) : QString();
}

JosekiStudyStatusPresenter::Banner JosekiStudyStatusPresenter::banner(const JosekiStudyCoordinator& study)
{
    using Role = AppTheme::Role;
    const JosekiStudySession& session = *study.session();
    const bool practical = study.origin() == JosekiStudyCoordinator::Origin::PracticalDrill;
    if (session.mode() == JosekiStudySession::Mode::Guided) return guidedBanner(session);
    if (!session.isCompleted()) return answerBanner(session, practical);

    const JosekiReview::Queue* review = study.review();
    if (!review) {
        return {Role::SuccessBanner, tr("レッスン完了！ 正答率: %1%").arg(session.drillAccuracyPercent())};
    }
    if (review->isFinished()) {
        return {Role::SuccessBanner,
                (practical ? tr("ドリル完了！ %1 問中 %2 問を一度で正解しました。")
                           : tr("復習完了！ %1 問中 %2 問を一度で正解しました。"))
                    .arg(review->total())
                    .arg(review->firstTryCorrect())};
    }
    return {Role::SuccessBanner, session.missedPositions().isEmpty()
                                     ? tr("正解！")
                                     : tr("正解！ この問題は最後にもう一度出します。")};
}

JosekiStudyStatusPresenter::Banner JosekiStudyStatusPresenter::guidedBanner(const JosekiStudySession& session)
{
    using Role = AppTheme::Role;
    if (session.isInDetour()) {
        return {Role::InfoBanner, tr("変化・ワナを確認中（%1手目）").arg(session.currentPly())};
    }
    if (session.isInBranch()) {
        return {Role::InfoBanner, tr("変化の手順: %1 / %2 手")
                                      .arg(session.currentPly())
                                      .arg(session.guidedLineLength())};
    }
    return {Role::InfoBanner, tr("解説モード: %1 / %2 手").arg(session.currentPly()).arg(session.mainLineLength())};
}

JosekiStudyStatusPresenter::Banner JosekiStudyStatusPresenter::answerBanner(const JosekiStudySession& session,
                                                                            bool practicalDrill)
{
    using Outcome = JosekiStudySession::MoveOutcome;
    using Role = AppTheme::Role;
    const JosekiStudySession::Feedback& feedback = session.currentFeedback();
    const bool correct = feedback.outcome == Outcome::Correct || feedback.outcome == Outcome::CorrectAlternative
        || feedback.outcome == Outcome::Transposition;
    if (correct && session.acceptsLearnerMove()) {
        // 相手が応じた後。正解の知らせのままだと、次に何をするかが分からない
        return {Role::InfoBanner, tr("あなたの番です。次の手を指してください。")};
    }

    switch (feedback.outcome) {
    case Outcome::Correct:
        return {Role::SuccessBanner,
                practicalDrill ? tr("正解！ エンジンの最善手です。") : tr("正解！ 本筋の定跡手です。")};
    case Outcome::CorrectAlternative:
        return {Role::SuccessBanner, tr("正解（別解）！ 有力な手順です。")};
    case Outcome::Transposition:
        return {Role::SuccessBanner, tr("正解（手順前後）！ 同じ形に合流できます。")};
    case Outcome::CommonMistake:
        return {Role::ErrorBanner,
                (practicalDrill ? tr("%1 は実戦で指した手です。\n手は戻してあります。より良い手を探してください。")
                                : tr("%1 は悪手です。\n手は戻してあります。指し直してください。"))
                    .arg(moveLabel(feedback.playedFromSfen, feedback.playedMoveUsi))};
    case Outcome::OffBook:
        return {Role::WarningBanner,
                (practicalDrill ? tr("%1 は最善手と異なる手です。\n手は戻してあります。別の手を指すか、Shidare で調べられます。")
                                : tr("%1 は定跡にない手です。\n手は戻してあります。別の手を指してください。"))
                    .arg(moveLabel(feedback.playedFromSfen, feedback.playedMoveUsi))};
    case Outcome::NotAcceptingInput:
    case Outcome::Illegal:
        break;
    }
    if (!session.acceptsLearnerMove()) {
        return {Role::InfoBanner, tr("相手の応手を待っています…")};
    }
    return {Role::InfoBanner,
            practicalDrill ? tr("あなたの番です。この局面の最善手を盤上で指してください。")
                           : tr("あなたの番です。定跡手を盤上で指してください。")};
}

QString JosekiStudyStatusPresenter::playedNote(const QString& message, const QString& fromSfen,
                                               const QString& usualMoveUsi)
{
    if (usualMoveUsi.isEmpty()) return message;
    // 手順前後の手には教材の解説がないので、コースで先に指す手を示す
    return tr("手順前後です。このコースでは %1 を先に指しますが、残りの手を指せば同じ形になります。")
        .arg(moveLabel(fromSfen, usualMoveUsi));
}

QString JosekiStudyStatusPresenter::note(const JosekiStudySession::Feedback& feedback, JosekiStudySession::Mode mode)
{
    const QString played = playedNote(feedback.message, feedback.playedFromSfen, feedback.usualMoveUsi);
    const QString learner =
        playedNote(feedback.learnerMessage, feedback.learnerFromSfen, feedback.learnerUsualMoveUsi);
    if (!learner.isEmpty()) {
        QStringList notes{tr("あなたの手 %1: %2")
                              .arg(moveLabel(feedback.learnerFromSfen, feedback.learnerMoveUsi), learner)};
        if (!played.isEmpty()) {
            notes.append(tr("相手の手 %1: %2")
                             .arg(moveLabel(feedback.playedFromSfen, feedback.playedMoveUsi), played));
        }
        return notes.join(QLatin1Char('\n'));
    }
    if (!played.isEmpty()) return played;
    return mode == JosekiStudySession::Mode::Guided
        ? tr("「次へ」・→ キー・手順バーで、1手ずつ解説を確認できます。")
        : tr("迷ったときは「ヒント」ボタンで動かす駒や移動先を確認できます。");
}

QString JosekiStudyStatusPresenter::drillProgress(const JosekiStudyCoordinator& study)
{
    if (const JosekiReview::Queue* review = study.review()) {
        return tr("一度で正解: %1 ／ 全 %2 問").arg(review->firstTryCorrect()).arg(review->total());
    }
    const JosekiStudySession& session = *study.session();
    if (study.origin() != JosekiStudyCoordinator::Origin::Course) {
        // 手持ちの定跡は手順の終わりが決まっていないので、残りの手数を出せない
        return tr("手数: %1 ／ 初回正答率: %2%").arg(session.currentPly()).arg(session.drillAccuracyPercent());
    }
    const auto steps = session.drillSteps();
    const auto remaining = steps.count(JosekiStudySession::DrillStep::Current)
        + steps.count(JosekiStudySession::DrillStep::Upcoming);
    return tr("残り %1 手 ／ 初回正答率: %2%").arg(remaining).arg(session.drillAccuracyPercent());
}

QString JosekiStudyStatusPresenter::refutation(const JosekiRefutationReplay& replay)
{
    if (replay.isActive()) return tr("反撃手順を確認中: %1 / %2 手").arg(replay.ply()).arg(replay.length());
    return replay.origin() == JosekiRefutationReplay::Origin::Engine
        ? tr("Shidare の反撃読み筋（%1手）を盤上で確認できます。").arg(replay.length())
        : tr("この悪手に対する反撃手順（%1手）を確認できます。").arg(replay.length());
}

QString JosekiStudyStatusPresenter::analysisRunning()
{
    return tr("Shidare で定跡外の手を調べています…");
}

QString JosekiStudyStatusPresenter::analysis(const JosekiDeviationAnalyzer::Result& result)
{
    QStringList lines{tr("[%1 簡易解析] %2")
                          .arg(result.engineDisplayName, moveLabel(result.beforeSfen, result.playedMoveUsi))};
    if (result.comparableChange) {
        const int change = *result.comparableChange;
        const QString verdict = change <= kBadDropCp ? tr("（大きく悪化）")
            : change <= kDoubtfulDropCp              ? tr("（やや疑問）")
                                                     : tr("（有力・一局）");
        // 詰みは点数で表せないので、差でなく、それぞれの評価を並べる
        lines.append(result.scoreDiffCp
            ? tr("評価値差: %1 cp %2").arg(ScoreText::fromViewer(UsiScore::cp(*result.scoreDiffCp)), verdict)
            : tr("最善手 %1 → 指した手 %2 %3").arg(ScoreText::fromViewer(result.beforeScore),
                                                 ScoreText::fromViewer(result.afterScore), verdict));
    }
    if (!result.refutationPv.isEmpty()) {
        lines.append(tr("相手の最善応手: %1").arg(moveLabel(result.afterSfen, result.refutationPv.first())));
    }
    return lines.join(QLatin1Char('\n'));
}

QString JosekiStudyStatusPresenter::analysisFailed(const QString& reason)
{
    return tr("Shidare 解析を実行できませんでした: %1").arg(reason);
}

QString JosekiStudyStatusPresenter::bestMove(const JosekiDeviationAnalyzer::Result& result)
{
    return tr("おすすめの手: %1").arg(moveLabel(result.beforeSfen, result.bestMoveUsi));
}
