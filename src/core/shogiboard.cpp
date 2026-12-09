/// @file shogiboard.cpp
/// @brief 表示に使う盤（局面の値の包みと、変更の知らせ）の実装

#include "shogiboard.h"
#include "boardcoordinates.h"
#include "logcategories.h"

#include "errorbus.h"

#include <utility>

// ============================================================
// 初期化・局面
// ============================================================

ShogiBoard::ShogiBoard(QObject* parent)
    : QObject(parent)
{
}

void ShogiBoard::setPosition(const Position& position)
{
    m_position = position;
    // ShogiView::setBoardのconnectで再描画がトリガされる
    emit boardReset();
}

void ShogiBoard::replacePosition(const Position& next)
{
    // 変わったマスと駒台と手番だけを知らせる
    const Position before = std::exchange(m_position, next);
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = 1; file <= Position::kFiles; ++file) {
            if (before.pieceAt(file, rank) != m_position.pieceAt(file, rank)) emit dataChanged(file, rank);
        }
    }
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (int kind = 0; kind < kHandKindCount; ++kind) {
            const Piece piece = makePiece(side, static_cast<PieceKind>(kind));
            if (before.handCount(piece) != m_position.handCount(piece)) emit standChanged(piece);
        }
    }
    if (before.sideToMove() != m_position.sideToMove()) emit turnChanged(m_position.sideToMove());
}

void ShogiBoard::setSfen(const QString& sfenStr)
{
    QString error;
    // 欄の数が違う文字列（SFEN でないもの）は知らせない。4つの欄の中身（盤・持ち駒）が読めないときだけ知らせる
    if (!trySetSfen(sfenStr, &error) && !error.isEmpty() && sfenStr.count(QLatin1Char(' ')) == 3) {
        ErrorBus::instance().postMessage(ErrorBus::ErrorLevel::Error, error);
    }
}

bool ShogiBoard::trySetSfen(const QString& sfenStr, QString* error)
{
    const std::optional<Position> position = Position::fromSfen(sfenStr, error);
    if (!position) {
        qCWarning(lcCore, "Invalid SFEN: %s", qUtf8Printable(sfenStr.left(200)));
        return false;
    }
    setPosition(*position);
    return true;
}

void ShogiBoard::setCurrentPlayer(Turn turn)
{
    if (m_position.sideToMove() == turn) return;
    m_position.setSideToMove(turn);
    emit turnChanged(turn);
}

// ============================================================
// 盤面アクセス
// ============================================================

Piece ShogiBoard::pieceAt(const BoardLocation& loc) const
{
    return BoardCoordinates::pieceAt(m_position, loc);
}

bool ShogiBoard::isPieceAvailable(const BoardLocation& loc) const
{
    return BoardCoordinates::isAvailable(m_position, loc);
}

QMap<Piece, int> ShogiBoard::pieceBox() const
{
    return m_position.pieceBox();
}

int ShogiBoard::pieceBoxCount(Piece piece) const
{
    return pieceBox().value(toBlack(demote(piece)), 0);
}
