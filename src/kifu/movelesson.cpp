/// @file movelesson.cpp
/// @brief 確認できた事実と、エンジンの想定手順を分けて説明する

#include "movelesson.h"

#include "enginemovevalidator.h"
#include "kifupresentation.h"
#include "pvtext.h"
#include "shoginotation.h"
#include "usiposition.h"
#include <algorithm>

namespace {

QString squareText(BoardSquare sq)
{
    if (KifuPresentation::options().notation == NotationStyle::Notation::Western)
        return UsiNotation::squareText(sq);
    return ShogiNotation::fileZenkaku(sq.file) + ShogiNotation::rankKanji(sq.rank);
}

QString label(const MoveEffects::Target& t)
{
    return KifuPresentation::piece(t.piece, t.square);
}

} // namespace

std::optional<MoveLesson> MoveLesson::make(const QString& sfen, const QStringList& line)
{
    const auto start = UsiPosition::fromSfen(sfen);
    if (!start || line.isEmpty()) return std::nullopt;
    const auto& before = start->position();
    const auto effects = MoveEffects::analyze(before, UsiMove::fromString(line.first()));
    if (!effects) return std::nullopt;
    MoveLesson lesson;
    lesson.effect = *effects;
    const auto positions = EngineMoveValidator::legalPositions(before, line.mid(0, 12));
    if (positions.size() < 2) return std::nullopt;
    for (const auto& pos : positions) lesson.sfens.append(pos.toSfen());
    lesson.moves = line.mid(0, positions.size() - 1);
    lesson.title = KifuPresentation::move(before, effects->move, KifuPresentation::options());
    lesson.explain(before, positions.at(1));
    if (lesson.moves.size() > 1) {
        const auto response = UsiMove::fromString(lesson.moves.at(1));
        const auto victim = positions.at(1).pieceAt(response.to);
        const auto answer = KifuPresentation::move(positions.at(1), response, KifuPresentation::options());
        if (victim != Piece::None) {
            lesson.reply = tr("この手順では、相手は %1 で %2 を取ります。")
                               .arg(answer, KifuPresentation::piece(victim, response.to));
        } else if (EngineMoveValidator::isInCheck(positions.at(2), before.sideToMove())) {
            lesson.reply = tr("この手順では、相手は %1 で王手をかけます。").arg(answer);
        }
        // 持ち駒の枚数の差では、途中で打った駒が損に見えてしまう。
        // 実際に取った駒だけを、成りを戻した種類で集計する。
        Position captures;
        int lastCapture = 0;
        for (int i = 0; i < lesson.moves.size(); ++i) {
            const auto target = UsiMove::fromString(lesson.moves.at(i)).to;
            const auto piece = positions.at(i).pieceAt(target);
            if (piece == Piece::None) continue;
            captures.addToHand(capturedToHand(piece));
            lastCapture = i + 1;
        }
        if (lastCapture > 2 || (lastCapture == 2 && effects->captured != Piece::None)) {
            const auto us = before.sideToMove();
            if (!lesson.reply.isEmpty()) lesson.reply += QLatin1Char('\n');
            lesson.reply += tr("この手順の %1 手目までに取った駒　指した側 %2 ／ 相手 %3")
                .arg(lastCapture).arg(KifuPresentation::hand(captures, us),
                                      KifuPresentation::hand(captures, opponent(us)));
        }
    }
    return lesson;
}

void MoveLesson::explain(const Position& before, const Position& after)
{
    const auto& e = effect;
    const auto& m = e.move;
    const auto who = KifuPresentation::piece(e.moved, m.to);
    pieceHint = m.isDrop()
        ? tr("持ち駒の %1 を打ってみましょう。").arg(
            KifuPresentation::options().notation == NotationStyle::Notation::Western
                ? pieceSfen(m.drop) : KifuPresentation::kanji(ShogiNotation::movePieceName(m.drop)))
        : tr("%1 を動かしてみましょう。").arg(KifuPresentation::piece(before.pieceAt(m.from), m.from));
    if (e.evasion) {
        hint = tr("王手です。玉を安全にする手を探しましょう。");
        reasons << tr("自玉への王手を解消します。");
    }
    if (e.check) {
        if (hint.isEmpty()) hint = tr("相手の玉に王手をかけられますか？");
        reasons << (e.mate ? tr("王手です。相手には合法な応手がなく、詰みです。")
                           : tr("王手なので、相手はまず玉を守る必要があります。"));
    }
    if (!e.rookDefense.isEmpty()) {
        const auto square = UsiMove::fromString(e.rookDefense.first()).to;
        focus.append(square);
        if (hint.isEmpty()) hint = tr("相手の飛車の前にある %1 に注目しましょう。").arg(squareText(square));
        reasons << tr("%1 が %2 を守ります。相手が歩を交換して飛車で出れば、その飛車を取れます。")
                       .arg(who, squareText(square));
        reasons << tr("受けの例　%1").arg(KifuPresentation::pv(PvText::play(after.toSfen(), e.rookDefense)));
    }
    if (e.captured != Piece::None) {
        if (hint.isEmpty()) hint = tr("どの相手駒を取れますか？");
        reasons << tr("%1 を取り、持ち駒に加えます。").arg(KifuPresentation::piece(e.captured, m.to));
    }
    if (!e.fork.isEmpty()) {
        if (hint.isEmpty()) hint = tr("一つの駒で二つの目標を狙える場所を探しましょう。");
        QStringList targets;
        for (const auto sq : e.fork) targets << KifuPresentation::piece(after.pieceAt(sq), sq);
        reasons << (e.kingRookFork ? tr("王手飛車取りの形です。%1 を同時に狙います。")
                                    : tr("両取りの形です。%1 を同時に狙います。")).arg(targets.join(QStringLiteral(" / ")));
        focus += e.fork;
    } else {
        for (const auto& target : e.attacks) {
            if (pieceKind(target.piece) == PieceKind::King) continue;
            focus.append(target.square);
            reasons << (target.defended ? tr("%1 に新たに利きます。相手の守りもあります。")
                                        : tr("ほかの相手駒の利きがない浮き駒 %1 を狙います。")).arg(label(target));
            break;
        }
    }
    if (e.openedBishop.isValid()) {
        focus.append(e.openedBishop);
        reasons << tr("%1 の斜めの道が開き、遠くまで利くようになります。")
                       .arg(KifuPresentation::piece(after.pieceAt(e.openedBishop), e.openedBishop));
    }
    if (!e.guards.isEmpty() && e.rookDefense.isEmpty()) {
        const auto& guard = e.guards.first();
        focus.append(guard.square);
        reasons << tr("%1 を守る味方の利きが増えます。").arg(label(guard));
    }
    if (!e.exposed.isEmpty()) {
        const auto& exposed = e.exposed.first();
        focus.append(exposed.square);
        reasons << tr("注意。%1 の守りが外れ、相手から取れる形です。").arg(label(exposed));
    }
    if (e.canTakeMovedPiece)
        reasons << tr("相手は次に %1 を取れます。取り返す手も考えましょう。").arg(who);
    if (reasons.isEmpty() && !e.gained.isEmpty()) {
        const auto sq = e.gained.first();
        focus.append(sq);
        reasons << tr("%1 に味方の利きが増えます。").arg(squareText(sq));
    }
    if (reasons.isEmpty()) reasons << tr("この手の狙いは特定できません。手順を進めて比べてください。");
    if (hint.isEmpty()) hint = focus.isEmpty() ? tr("駒の利きがどう変わるか考えましょう。")
        : tr("%1 に利く駒に注目しましょう。").arg(squareText(focus.first()));
}

QString MoveLesson::text() const
{
    QStringList lines = reasons;
    if (!reply.isEmpty()) lines << reply;
    return lines.join(QLatin1Char('\n'));
}

QString MoveLesson::line() const
{
    return KifuPresentation::pv(PvText::play(sfens.value(0), moves));
}

QString MoveLesson::describe(const QString& sfen, const QStringList& line)
{
    const auto lesson = make(sfen, line);
    return lesson ? lesson->text() : QString();
}

QString MoveLesson::compareDefense(const MoveLesson& defense, const MoveLesson& other)
{
    if (defense.sfens.value(0) != other.sfens.value(0)) return {};
    if (other.moves.size() > 1) {
        const auto reply = UsiMove::fromString(other.moves.at(1));
        const auto alternate = Position::fromSfen(other.sfens.value(1));
        const auto defended = Position::fromSfen(defense.sfens.value(1));
        if (!alternate || !defended) return {};
        const Piece victim = alternate->pieceAt(reply.to);
        // 同じ場所に同じ駒があり、別の相手駒でもそこを取れない場合だけ断言する。
        if (victim != Piece::None && defended->pieceAt(reply.to) == victim) {
            const auto moves = EngineMoveValidator::legalMoves(EngineMoveValidator::load(*defended));
            if (std::none_of(moves.cbegin(), moves.cend(), [&](const UsiMove& m) { return m.to == reply.to; })) {
                return tr("%1 には %2 で %3 を取られます。%4 なら、次の手でこの駒を取られません。")
                    .arg(other.title, KifuPresentation::move(*alternate, reply, KifuPresentation::options()),
                         KifuPresentation::piece(victim, reply.to), defense.title);
            }
        }
    }
    const auto& example = defense.effect.rookDefense;
    if (example.size() != 4) return {};
    const auto start = Position::fromSfen(other.sfens.value(1));
    if (!start) return {};
    const auto exchange = example.first(3);
    const auto line = EngineMoveValidator::legalPositions(*start, exchange);
    if (line.size() != 4) return {};
    const auto dest = UsiMove::fromString(exchange.last()).to;
    const auto captures = EngineMoveValidator::legalMoves(EngineMoveValidator::load(line.last()));
    if (std::any_of(captures.cbegin(), captures.cend(), [dest](const UsiMove& m) { return m.to == dest; }))
        return {};
    return tr("%1 なら %2 と進んだとき、すぐに飛車を取れません。%3 なら取れます。")
        .arg(other.title, KifuPresentation::pv(PvText::play(start->toSfen(), exchange)), defense.title);
}
