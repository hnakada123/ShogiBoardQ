#ifndef MOVELESSON_H
#define MOVELESSON_H

/// @file movelesson.h
/// @brief 合法な読み筋と着手の効果をひとまとめにした解説（対局・検討・棋譜・復習で共通）

#include "moveeffects.h"

#include <QCoreApplication>

struct MoveLesson {
    Q_DECLARE_TR_FUNCTIONS(MoveLesson)
public:
    MoveEffects effect;
    QStringList moves; ///< 先頭は解説する手
    QStringList sfens; ///< 先頭は指す前
    QString title;
    QStringList reasons;
    QString reply;
    QList<BoardSquare> focus;
    QString hint;
    QString pieceHint;

    QString text() const;
    QString line() const;
    /// 先頭が不正なら空。後続の読み筋は最初の違法手の手前で打ち切る。
    static std::optional<MoveLesson> make(const QString& sfen, const QStringList& line);
    static QString describe(const QString& sfen, const QStringList& line);
    /// 飛車先の受けを別の手と比較し、同じ歩の交換で飛車を取れない場合だけ例を返す
    static QString compareDefense(const MoveLesson& defense, const MoveLesson& other);

private:
    void explain(const Position& before, const Position& after);
};

/// 指導対局ダイアログの現在状態スナップショット（GUI・自動化 API 間で JSON 変換を介さず受け渡す値型）
struct CoachSnapshot {
    enum class State { Unavailable, Closed, Waiting, Analyzing, Ready, Hint, Explained };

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

#endif // MOVELESSON_H
