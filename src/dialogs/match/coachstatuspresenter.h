#ifndef COACHSTATUSPRESENTER_H
#define COACHSTATUSPRESENTER_H

/// @file coachstatuspresenter.h
/// @brief 指導盤に出す文（案内・見出し・解説・評価値の比較・AI に渡す根拠）を、進行の状態から作る

#include <QCoreApplication>
#include <QString>

class CoachSession;
struct MoveLesson;

/// 指導盤の文。状態は持たない
class CoachStatusPresenter
{
    Q_DECLARE_TR_FUNCTIONS(CoachStatusPresenter)

public:
    /// 何をする画面かの案内
    static QString status(const CoachSession& session);
    static QString title(const CoachSession& session);
    static QString notes(const CoachSession& session);
    /// 「ヒント」ボタンの文（次に何が起きるか）
    static QString hintAction(const CoachSession& session);
    /// 候補手と比べる手の呼び名
    static QString alternativeName(const CoachSession& session);
    /// 候補手と試した手の評価値の比較（比べていなければ空）
    static QString scoreNote(const CoachSession& session);
    /// 見せている解説の根拠（AI への質問と自動化 API に渡す。解説を見せていなければ空）
    static QString evidence(const CoachSession& session);

private:
    static QString lessonNotes(const CoachSession& session, const MoveLesson& lesson);
};

#endif // COACHSTATUSPRESENTER_H
