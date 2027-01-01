/// @file coachingjson.cpp
/// @brief 指導対局・盤面効果・局面検証の JSON 表現の実装

#include "coachingjson.h"

#include "enginemovevalidator.h"
#include "piecerules.h"
#include "sfenutils.h"

#include <QJsonArray>
#include <algorithm>

namespace {

QJsonArray squaresToJson(const QList<BoardSquare>& squares)
{
    QJsonArray array;
    for (const BoardSquare sq : squares) {
        const QString text = UsiNotation::squareText(sq);
        if (!text.isEmpty()) array.append(text);
    }
    return array;
}

QJsonArray targetsToJson(const QList<MoveEffects::Target>& targets)
{
    QJsonArray array;
    for (const MoveEffects::Target& target : targets) {
        QJsonObject obj;
        obj[QStringLiteral("square")] = UsiNotation::squareText(target.square);
        obj[QStringLiteral("piece")] = pieceSfen(target.piece);
        obj[QStringLiteral("defended")] = target.defended;
        array.append(obj);
    }
    return array;
}

QJsonObject captureSummary(const MoveLesson& lesson)
{
    if (lesson.moves.isEmpty() || lesson.sfens.size() < 2) return {};
    const auto firstPos = Position::fromSfen(lesson.sfens.first());
    if (!firstPos) return {};
    Position captures;
    int lastCapture = 0;
    const qsizetype count = std::min(lesson.moves.size(), lesson.sfens.size() - 1);
    for (qsizetype i = 0; i < count; ++i) {
        const auto pos = Position::fromSfen(lesson.sfens.at(i));
        if (!pos) break;
        const UsiMove move = UsiMove::fromString(lesson.moves.at(i));
        const Piece piece = pos->pieceAt(move.to);
        if (piece == Piece::None) continue;
        captures.addToHand(capturedToHand(piece));
        lastCapture = static_cast<int>(i) + 1;
    }
    if (lastCapture == 0) return {};
    const Turn mover = firstPos->sideToMove();
    QJsonObject obj;
    obj[QStringLiteral("up_to_ply")] = lastCapture;
    obj[QStringLiteral("mover")] = CoachingJson::handCounts(captures, mover);
    obj[QStringLiteral("opponent")] = CoachingJson::handCounts(captures, opponent(mover));
    return obj;
}

QJsonArray boardRows(const Position& position)
{
    QJsonArray rows;
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        QStringList cells;
        cells.reserve(Position::kFiles);
        for (int file = Position::kFiles; file >= 1; --file) {
            const Piece piece = position.pieceAt(file, rank);
            const QString token = piece == Piece::None ? QStringLiteral(".") : pieceSfen(piece);
            cells.append(token.rightJustified(2, QLatin1Char(' ')));
        }
        const QChar rankChar(u'a' + rank - 1);
        rows.append(QStringLiteral("%1: %2").arg(rankChar, cells.join(QLatin1Char(' '))));
    }
    return rows;
}

} // namespace

QString CoachingJson::turnText(Turn turn)
{
    return turn == Turn::Black ? QStringLiteral("b") : QStringLiteral("w");
}

QJsonObject CoachingJson::handCounts(const Position& position, Turn side)
{
    QJsonObject obj;
    for (const PieceKind kind : PieceRules::kHandOrder) {
        const int count = position.handCount(makePiece(side, kind));
        if (count > 0) obj[pieceSfen(makePiece(Turn::Black, kind))] = count;
    }
    return obj;
}

QJsonObject CoachingJson::effects(const MoveEffects& effect)
{
    QJsonObject obj;
    obj[QStringLiteral("move")] = effect.move.toString();
    obj[QStringLiteral("moved_piece")] = pieceSfen(effect.moved);
    if (effect.captured != Piece::None) obj[QStringLiteral("captured_piece")] = pieceSfen(effect.captured);
    obj[QStringLiteral("check")] = effect.check;
    obj[QStringLiteral("mate")] = effect.mate;
    obj[QStringLiteral("evasion")] = effect.evasion;
    obj[QStringLiteral("can_take_moved_piece")] = effect.canTakeMovedPiece;
    obj[QStringLiteral("gained_control")] = squaresToJson(effect.gained);
    obj[QStringLiteral("lost_control")] = squaresToJson(effect.lost);
    obj[QStringLiteral("attacks")] = targetsToJson(effect.attacks);
    obj[QStringLiteral("guards")] = targetsToJson(effect.guards);
    obj[QStringLiteral("exposed")] = targetsToJson(effect.exposed);
    obj[QStringLiteral("fork")] = squaresToJson(effect.fork);
    obj[QStringLiteral("king_rook_fork")] = effect.kingRookFork;
    if (effect.openedBishop.isValid()) obj[QStringLiteral("opened_bishop")] = UsiNotation::squareText(effect.openedBishop);
    obj[QStringLiteral("rook_defense")] = QJsonArray::fromStringList(effect.rookDefense);
    return obj;
}

QJsonObject CoachingJson::lesson(const MoveLesson& lesson)
{
    QJsonObject obj;
    obj[QStringLiteral("sfen")] = lesson.sfens.value(0);
    if (lesson.sfens.size() > 1) obj[QStringLiteral("after_sfen")] = lesson.sfens.value(1);
    obj[QStringLiteral("move")] = lesson.moves.value(0);
    obj[QStringLiteral("moves")] = QJsonArray::fromStringList(lesson.moves);
    obj[QStringLiteral("sfens")] = QJsonArray::fromStringList(lesson.sfens);
    obj[QStringLiteral("effects")] = effects(lesson.effect);
    obj[QStringLiteral("focus")] = squaresToJson(lesson.focus);
    if (const QJsonObject captures = captureSummary(lesson); !captures.isEmpty()) {
        obj[QStringLiteral("captures")] = captures;
    }
    obj[QStringLiteral("title")] = lesson.title;
    obj[QStringLiteral("reasons")] = QJsonArray::fromStringList(lesson.reasons);
    if (!lesson.reply.isEmpty()) obj[QStringLiteral("reply")] = lesson.reply;
    obj[QStringLiteral("line")] = lesson.line();
    return obj;
}

QJsonObject CoachingJson::hint(const MoveLesson& lesson, int level)
{
    QJsonObject obj;
    if (level < 1) return obj;

    const MoveEffects& e = lesson.effect;
    obj[QStringLiteral("focus")] = squaresToJson(lesson.focus);
    obj[QStringLiteral("hint")] = lesson.hint;

    const bool attacksUndefended = std::any_of(e.attacks.cbegin(), e.attacks.cend(), [](const MoveEffects::Target& t) {
        return pieceKind(t.piece) != PieceKind::King && !t.defended;
    });
    QJsonObject themes;
    themes[QStringLiteral("check")] = e.check;
    themes[QStringLiteral("mate")] = e.mate;
    themes[QStringLiteral("evasion")] = e.evasion;
    themes[QStringLiteral("capture")] = e.captured != Piece::None;
    themes[QStringLiteral("fork")] = !e.fork.isEmpty();
    themes[QStringLiteral("king_rook_fork")] = e.kingRookFork;
    themes[QStringLiteral("rook_defense")] = !e.rookDefense.isEmpty();
    themes[QStringLiteral("opened_bishop")] = e.openedBishop.isValid();
    themes[QStringLiteral("guard")] = !e.guards.isEmpty();
    themes[QStringLiteral("attack_undefended")] = attacksUndefended;
    obj[QStringLiteral("themes")] = themes;

    if (level < 2) return obj;

    obj[QStringLiteral("piece_hint")] = lesson.pieceHint;
    obj[QStringLiteral("is_drop")] = e.move.isDrop();
    if (const auto before = Position::fromSfen(lesson.sfens.value(0))) {
        const Piece movingPiece = e.move.isDrop()
            ? e.move.dropPieceFor(before->sideToMove())
            : before->pieceAt(e.move.from);
        if (movingPiece != Piece::None) obj[QStringLiteral("piece")] = pieceSfen(movingPiece);
    }
    if (!e.move.isDrop() && e.move.from.isValid()) {
        obj[QStringLiteral("from_square")] = UsiNotation::squareText(e.move.from);
    }

    if (level < 3) return obj;

    obj[QStringLiteral("to_square")] = UsiNotation::squareText(e.move.to);
    obj[QStringLiteral("move")] = e.move.toString();
    return obj;
}

QJsonObject CoachingJson::score(const UsiScore& value)
{
    QJsonObject obj;
    if (value.isNone()) return obj;
    if (value.isCp()) {
        obj[QStringLiteral("score_cp")] = value.value;
    } else if (value.isMate()) {
        obj[QStringLiteral("score_mate")] = value.mateCountKnown ? value.value : value.mateSign();
        obj[QStringLiteral("mate_plies_known")] = value.mateCountKnown;
        obj[QStringLiteral("mate_win")] = value.mateWin;
    }
    if (value.bound == UsiScore::Bound::Lower) obj[QStringLiteral("bound")] = QStringLiteral("lower");
    else if (value.bound == UsiScore::Bound::Upper) obj[QStringLiteral("bound")] = QStringLiteral("upper");
    return obj;
}

QJsonObject CoachingJson::context(const CoachSnapshot& snapshot)
{
    QJsonObject obj;
    obj[QStringLiteral("can_coach")] = snapshot.canCoach;
    obj[QStringLiteral("open")] = snapshot.open;

    using State = CoachSnapshot::State;
    if (!snapshot.canCoach || snapshot.state == State::Unavailable) {
        obj[QStringLiteral("state")] = QStringLiteral("unavailable");
        return obj;
    }
    if (!snapshot.open || snapshot.state == State::Closed) {
        obj[QStringLiteral("state")] = QStringLiteral("closed");
        if (!snapshot.mainSfen.isEmpty()) obj[QStringLiteral("main_sfen")] = snapshot.mainSfen;
        return obj;
    }

    obj[QStringLiteral("sfen")] = snapshot.sfen;
    if (!snapshot.sfen.isEmpty()) {
        obj[QStringLiteral("turn")] = turnText(SfenUtils::sideToMove(snapshot.sfen));
    }
    obj[QStringLiteral("mode")] = snapshot.review ? QStringLiteral("review") : QStringLiteral("practice");
    obj[QStringLiteral("playing")] = snapshot.playing;

    if (snapshot.state == State::Waiting) {
        obj[QStringLiteral("state")] = QStringLiteral("waiting");
        return obj;
    }
    if (snapshot.state == State::Analyzing) {
        obj[QStringLiteral("state")] = QStringLiteral("analyzing");
        return obj;
    }
    if (snapshot.state == State::Ready || snapshot.hintLevel <= 0 || !snapshot.candidate) {
        obj[QStringLiteral("state")] = QStringLiteral("ready");
        obj[QStringLiteral("hint_level")] = 0;
        return obj;
    }
    if (snapshot.state == State::Hint || snapshot.hintLevel < 4) {
        obj[QStringLiteral("state")] = QStringLiteral("hint");
        obj[QStringLiteral("hint_level")] = snapshot.hintLevel;
        const QJsonObject hintObj = hint(*snapshot.candidate, snapshot.hintLevel);
        for (auto it = hintObj.constBegin(); it != hintObj.constEnd(); ++it) {
            obj.insert(it.key(), it.value());
        }
        return obj;
    }

    obj[QStringLiteral("state")] = QStringLiteral("explained");
    obj[QStringLiteral("hint_level")] = 4;
    obj[QStringLiteral("selected")] = (snapshot.alternative && snapshot.alternativeSelected)
        ? QStringLiteral("alternative")
        : QStringLiteral("candidate");
    obj[QStringLiteral("candidate")] = lesson(*snapshot.candidate);
    if (snapshot.alternative) {
        obj[QStringLiteral("alternative")] = lesson(*snapshot.alternative);
        QString diff = MoveLesson::compareDefense(*snapshot.candidate, *snapshot.alternative);
        if (diff.isEmpty()) diff = MoveLesson::compareDefense(*snapshot.alternative, *snapshot.candidate);
        if (!diff.isEmpty()) obj[QStringLiteral("defense_comparison")] = diff;
    }
    if (!snapshot.scoreNote.isEmpty()) obj[QStringLiteral("score_note")] = snapshot.scoreNote;
    if (!snapshot.evidence.isEmpty()) obj[QStringLiteral("evidence")] = snapshot.evidence;
    return obj;
}

QJsonObject CoachingJson::inspectPosition(const Position& start, const QStringList& appliedMoves,
                                          bool includeLegalMoves, QString* error)
{
    Position current = start;
    auto ctx = EngineMoveValidator::load(current);
    QJsonArray applied;
    for (qsizetype i = 0; i < appliedMoves.size(); ++i) {
        const QString& moveText = appliedMoves.at(i);
        const auto parsed = UsiMove::parse(moveText);
        if (!parsed || !EngineMoveValidator::applyIfLegal(ctx, *parsed)) {
            if (error) *error = QStringLiteral("Illegal or malformed USI move at ply %1: %2").arg(i + 1).arg(moveText);
            return {};
        }
        const Piece captured = current.pieceAt(parsed->to);
        if (!current.apply(*parsed, Position::DropRule::RequireHand)) {
            if (error) *error = QStringLiteral("Failed to apply USI move at ply %1: %2").arg(i + 1).arg(moveText);
            return {};
        }
        const Piece moved = current.pieceAt(parsed->to);
        QJsonObject step;
        step[QStringLiteral("ply")] = static_cast<int>(i) + 1;
        step[QStringLiteral("move")] = parsed->toString();
        step[QStringLiteral("moved_piece")] = pieceSfen(moved);
        if (captured != Piece::None) step[QStringLiteral("captured_piece")] = pieceSfen(captured);
        step[QStringLiteral("check")] = EngineMoveValidator::checkCount(ctx) > 0;
        step[QStringLiteral("sfen")] = current.toSfen();
        applied.append(step);
    }

    QJsonArray pieces;
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = Position::kFiles; file >= 1; --file) {
            const Piece piece = current.pieceAt(file, rank);
            if (piece == Piece::None) continue;
            QJsonObject item;
            item[QStringLiteral("square")] = UsiNotation::squareText(BoardSquare{file, rank});
            item[QStringLiteral("file")] = file;
            item[QStringLiteral("rank")] = rank;
            item[QStringLiteral("piece")] = pieceSfen(piece);
            pieces.append(item);
        }
    }

    const QList<UsiMove> legal = EngineMoveValidator::legalMoves(ctx);
    QJsonObject hands;
    hands[QStringLiteral("black")] = handCounts(current, Turn::Black);
    hands[QStringLiteral("white")] = handCounts(current, Turn::White);

    QJsonObject obj;
    obj[QStringLiteral("start_sfen")] = start.toSfen();
    obj[QStringLiteral("sfen")] = current.toSfen();
    obj[QStringLiteral("turn")] = turnText(current.sideToMove());
    obj[QStringLiteral("move_number")] = current.moveNumber();
    obj[QStringLiteral("in_check")] = EngineMoveValidator::checkCount(ctx) > 0;
    obj[QStringLiteral("hands")] = hands;
    obj[QStringLiteral("pieces")] = pieces;
    obj[QStringLiteral("board_rows")] = boardRows(current);
    obj[QStringLiteral("legal_move_count")] = static_cast<int>(legal.size());
    if (includeLegalMoves) {
        QStringList moveStrings;
        moveStrings.reserve(legal.size());
        for (const UsiMove& m : legal) moveStrings.append(m.toString());
        moveStrings.sort();
        obj[QStringLiteral("legal_moves")] = QJsonArray::fromStringList(moveStrings);
    }
    obj[QStringLiteral("applied_moves")] = applied;
    return obj;
}
