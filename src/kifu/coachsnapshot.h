#ifndef COACHSNAPSHOT_H
#define COACHSNAPSHOT_H

/// @file coachsnapshot.h
/// @brief 指導盤の現在の状態（画面・自動化 API の間で、JSON を介さずに受け渡す値）

#include "movelesson.h"

#include <QString>
#include <optional>

/// 指導盤の現在の状態。ヒントの段階では、まだ見せていない答えの文を含めない
struct CoachSnapshot {
    enum class State { Unavailable, Closed, Waiting, Analyzing, Ready, Hint, Explained };

    /// 答えと解説を見せている段階（1〜3 はヒント、0 はまだ何も見せていない）
    static constexpr int kAnswerLevel = 4;

    bool canCoach = false;
    bool open = false;
    State state = State::Unavailable;
    QString mainSfen;
    QString sfen;
    bool review = false;
    bool playing = false;
    int hintLevel = 0;
    bool alternativeSelected = false;
    std::optional<MoveLesson> candidate;
    std::optional<MoveLesson> alternative;
    QString scoreNote;
    QString evidence;
};

#endif // COACHSNAPSHOT_H
