/// @file coachstatuspresenter.cpp
/// @brief 指導盤に出す文の実装

#include "coachstatuspresenter.h"

#include "coachsession.h"
#include "scoretext.h"

#include <QStringList>

QString CoachStatusPresenter::status(const CoachSession& session)
{
    if (session.isReview()) return tr("選んだ手の解説です。矢印は次の手、色の付いたマスは注目点です。");
    return session.isPlaying() ? tr("本番の手はメインの盤で指します。指導中も時計は進みます。")
                               : tr("ここで試した手は棋譜に残りません。");
}

QString CoachStatusPresenter::title(const CoachSession& session)
{
    if (session.isSearching()) return tr("Shidare で調べています…");
    if (!session.failure().isEmpty()) return tr("解析を完了できませんでした");
    if (const MoveLesson* lesson = session.shownLesson()) return lesson->title;
    if (session.candidate()) return tr("ヒント %1 / 3").arg(session.level());
    return session.isWaiting() ? tr("相手の手を待っています") : tr("どの手を指しますか？");
}

QString CoachStatusPresenter::notes(const CoachSession& session)
{
    if (session.isSearching() || session.isWaiting()) return QString();
    if (!session.failure().isEmpty()) return session.failure();
    if (const MoveLesson* lesson = session.shownLesson()) return lessonNotes(session, *lesson);
    if (const MoveLesson* candidate = session.candidate()) {
        return session.level() == 1 ? candidate->hint
            : session.level() == 2  ? candidate->pieceHint
                                    : tr("青い矢印の手を考えてみましょう。");
    }
    return tr("この盤で一手試すと、Shidare の候補手と比べられます。\n\n「ヒント」は注目点、動かす駒、行き先の順に表示します。「この手の意味」で手順と解説を確認できます。");
}

QString CoachStatusPresenter::lessonNotes(const CoachSession& session, const MoveLesson& lesson)
{
    if (session.isShowingExample()) return lesson.reasons.join(QLatin1Char('\n'));
    QStringList parts{lesson.text()};
    const MoveLesson* candidate = session.candidate();
    const MoveLesson* alternative = session.alternative();
    if (candidate && alternative) {
        QString difference = MoveLesson::compareDefense(*candidate, *alternative);
        if (difference.isEmpty()) difference = MoveLesson::compareDefense(*alternative, *candidate);
        if (!difference.isEmpty()) parts << difference;
    }
    if (lesson.moves.size() > 1) parts << tr("想定手順\n%1").arg(lesson.line());
    const QString score = scoreNote(session);
    if (!score.isEmpty()) parts << score;
    if (!session.isReview()) parts << tr("最初の局面に戻すと、別の手を試せます。");
    return parts.join(QStringLiteral("\n\n"));
}

QString CoachStatusPresenter::hintAction(const CoachSession& session)
{
    if (session.shownLesson()) return tr("答えを隠す");
    return session.level() > 0 ? tr("次のヒント") : tr("ヒント");
}

QString CoachStatusPresenter::alternativeName(const CoachSession& session)
{
    return session.isReview() ? tr("実戦の手") : tr("試した手");
}

QString CoachStatusPresenter::scoreNote(const CoachSession& session)
{
    if (session.trialMatches()) return tr("試した手は Shidare の候補手と一致しました。");
    // 時間で止めた探索の最後の値には、ふつう上限・下限の印が付く。ほかの画面と同じく、目安として出す
    if (session.candidateScore().isNone() || session.trialScore().isNone()) return QString();
    return tr("指した側の評価値（目安）　候補手 %1 ／ 試した手 %2")
        .arg(ScoreText::fromViewer(session.candidateScore()), ScoreText::fromViewer(session.trialScore()));
}

QString CoachStatusPresenter::evidence(const CoachSession& session)
{
    const MoveLesson* lesson = session.shownLesson();
    if (!lesson) return QString();
    QStringList lines{session.position(), lesson->title, lesson->text(), lesson->line()};
    if (session.candidate() && session.alternative()) {
        const MoveLesson& other = session.isAlternativeSelected() ? *session.candidate() : *session.alternative();
        lines << tr("比較する手") << other.title << other.text() << other.line();
    }
    return lines.join(QLatin1Char('\n'));
}
