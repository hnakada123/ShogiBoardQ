#ifndef JOSEKIGUIDEDLINE_H
#define JOSEKIGUIDEDLINE_H

/// @file josekiguidedline.h
/// @brief 定跡学習の解説モードでたどっている手順（本筋・変化・ワナの一時閲覧）の値

#include "shogiposition.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

/**
 * @brief 解説モードで「今どの手順の何手目を見ているか」
 *
 * 本筋か、本筋から分かれた変化の手順を1手ずつたどり、ワナの手は手順を変えずに1手だけ見せる。
 * 教材と画面は知らない（どの手が変化・ワナかは JosekiStudySession が教材から決める）。
 */
class JosekiGuidedLine
{
public:
    /// 本筋の開始局面から始める（mainPositions は mainMoves の 0..N 手目の局面。空なら start だけ）
    void reset(const Position& start, const QStringList& mainMoves, const QList<Position>& mainPositions);

    const QStringList& moves() const { return m_moves; }
    int length() const { return static_cast<int>(m_positions.size()) - 1; }
    int mainLength() const { return static_cast<int>(m_mainPositions.size()) - 1; }
    /// 手順の上の手数（ワナの手を見ている間も、その前の局面の手数）
    int ply() const { return m_ply; }
    /// 見ている局面の手数（ワナの手を含む）
    int shownPly() const { return m_ply + (isInDetour() ? 1 : 0); }
    /// 見ている局面と、そこに至った手（開始局面なら空）
    const Position& position() const { return m_detour ? m_detour->position : m_positions.at(m_ply); }
    QString lastMove() const;
    /// 手順の上の1つ前の局面（開始局面なら nullptr）
    const Position* previousPosition() const { return m_ply > 0 ? &m_positions.at(m_ply - 1) : nullptr; }
    /// 手順の上の次の手（末尾なら空）
    QString nextMove() const { return m_moves.value(m_ply); }

    /// 変化が本筋から分かれた手数（本筋なら -1）
    int branchPly() const { return m_branchPly; }
    bool isInBranch() const { return m_branchPly >= 0; }
    bool isInDetour() const { return m_detour.has_value(); }

    /// ply 手目へ移る（ワナの手は閉じる。分かれた所まで戻ったら本筋に戻る）。たどる手順が替わったら true
    bool seek(int ply);
    /// ワナの手 move（指した後の局面 after）を1手だけ見せる
    void enterDetour(const QString& move, const Position& after) { m_detour = Detour{move, after}; }
    void leaveDetour() { m_detour.reset(); }
    /// 今の局面までの手順と局面（変化の手順を作る元）
    QStringList movesSoFar() const { return m_moves.mid(0, m_ply); }
    QList<Position> positionsSoFar() const { return m_positions.mid(0, m_ply + 1); }
    /// 今の局面で分かれる変化の手順に切り替える（手数は変えない）
    void enterBranch(const QStringList& moves, const QList<Position>& positions);

    /// 本筋の最後の局面に、始めてから初めて着いたか（1回だけ true）
    bool takeFirstArrivalAtMainEnd();

private:
    struct Detour {
        QString move;
        Position position;
    };

    void useMainLine();

    QStringList m_mainMoves;
    QList<Position> m_mainPositions{Position::hirate()};
    QStringList m_moves;                             ///< たどる手順（本筋か変化）
    QList<Position> m_positions{Position::hirate()}; ///< m_moves の 0..N 手目の局面
    int m_branchPly = -1;
    int m_ply = 0;
    std::optional<Detour> m_detour;
    bool m_arrivedAtMainEnd = false;
};

#endif // JOSEKIGUIDEDLINE_H
