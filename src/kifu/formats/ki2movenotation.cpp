/// @file ki2movenotation.cpp
/// @brief KI2 の指し手の文字列と、局面の上の指し手（USI）との対応の実装

#include "ki2movenotation.h"

#include "kifmovetext.h"

#include "enginemovevalidator.h"
#include "fmvattacks.h"
#include "fmvlegalcore.h"
#include "piecerules.h"
#include "shogiposition.h"
#include "shoginotation.h"

#include <QList>
#include <QStringList>
#include <algorithm>
#include <utility>

namespace {

/// 指す側から見て前へ動いた段数（正なら上がる、負なら引く、0 なら寄る）
int advance(BoardSquare from, BoardSquare to, Turn mover)
{
    return (mover == Turn::Black) ? from.rank - to.rank : to.rank - from.rank;
}

/// 指す側から見て右にあるほど大きい値（先手から見た右は筋の小さい側）
int rightness(BoardSquare square, Turn mover)
{
    return (mover == Turn::Black) ? -square.file : square.file;
}

/**
 * @brief 修飾語で移動元を絞る
 *
 * 右・左は候補のうち最も右・左の筋の駒、上・引・寄は動く向き、直は真っ直ぐ上がる駒。
 * 修飾語が2つあれば、右・左で絞ってから上・引・寄で絞る（「左上」は左の駒のうち上がる駒）。
 */
QList<BoardSquare> filterSources(QList<BoardSquare> sources, QStringView modifiers, BoardSquare to, Turn mover)
{
    const auto keepIf = [&sources](const auto& predicate) {
        QList<BoardSquare> kept;
        for (const BoardSquare& square : std::as_const(sources)) {
            if (predicate(square)) kept.append(square);
        }
        sources = std::move(kept);
    };
    const auto keepExtreme = [&sources, &keepIf, mover](int sign) {
        if (sources.isEmpty()) return;
        const auto byPosition = [mover, sign](BoardSquare a, BoardSquare b) {
            return sign * rightness(a, mover) < sign * rightness(b, mover);
        };
        const int best = rightness(*std::max_element(sources.cbegin(), sources.cend(), byPosition), mover);
        keepIf([best, mover](BoardSquare square) { return rightness(square, mover) == best; });
    };

    if (modifiers.contains(u'右')) keepExtreme(1);
    if (modifiers.contains(u'左')) keepExtreme(-1);
    if (modifiers.contains(u'上')) keepIf([to, mover](BoardSquare s) { return advance(s, to, mover) > 0; });
    if (modifiers.contains(u'引')) keepIf([to, mover](BoardSquare s) { return advance(s, to, mover) < 0; });
    if (modifiers.contains(u'寄')) keepIf([to, mover](BoardSquare s) { return advance(s, to, mover) == 0; });
    if (modifiers.contains(u'直')) {
        keepIf([to, mover](BoardSquare s) { return s.file == to.file && advance(s, to, mover) > 0; });
    }
    return sources;
}

/**
 * @brief 同じ駒が to へ動ける移動元から、from の駒を区別する修飾語を選ぶ（日本将棋連盟の棋譜の表記方法）
 *
 * 動作（上・引・寄）で区別できればそれを書き、できなければ位置（右・左）で区別する。
 * 金・銀などが真っ直ぐ1段上がるときは「直」。飛・角・竜・馬は「直」を使わず右・左で区別する。
 * 3枚以上で1字で区別できないときは、位置・動作の順に2字で書く（「左上」）。
 */
QString modifierFor(const QList<BoardSquare>& sources, BoardSquare from, BoardSquare to, Piece piece, Turn mover)
{
    if (sources.size() <= 1) return {};

    const int forward = advance(from, to, mover);
    const QString action = forward > 0 ? QStringLiteral("上")
                         : forward < 0 ? QStringLiteral("引") : QStringLiteral("寄");
    const Piece base = demote(toBlack(piece));
    const bool usesStraight = base != Piece::BlackRook && base != Piece::BlackBishop;

    QStringList candidates{action};
    if (usesStraight && forward > 0 && from.file == to.file) candidates << QStringLiteral("直");
    candidates << QStringLiteral("右") << QStringLiteral("左")
               << QStringLiteral("右") + action << QStringLiteral("左") + action;
    for (const QString& modifiers : std::as_const(candidates)) {
        const QList<BoardSquare> kept = filterSources(sources, modifiers, to, mover);
        if (kept.size() == 1 && kept.first() == from) return modifiers;
    }
    return {};
}

/// 指し手の一覧から、文字列が表す手を1つに決める
std::optional<UsiMove> resolveAmong(const QList<UsiMove>& moves, const KifMoveGrammar::MoveText& text,
                                    const Position& board, BoardSquare to, Turn mover)
{
    if (!text.drop) {
        // 盤上の同じ駒の移動。移動元ごとに、書かれた成・不成に合う手を1つ選ぶ
        QList<BoardSquare> sources;
        QList<UsiMove> chosen;
        for (const UsiMove& move : moves) {
            if (move.isDrop() || move.to != to || toBlack(board.pieceAt(move.from)) != text.piece) continue;
            if (text.promote && move.promote != *text.promote) continue;
            const qsizetype index = sources.indexOf(move.from);
            if (index < 0) {
                sources.append(move.from);
                chosen.append(move);
            } else if (!move.promote) {
                // 成・不成を書いていなければ不成の手（成るしかない手は成る手）
                chosen[index] = move;
            }
        }
        if (!sources.isEmpty()) {
            const QList<BoardSquare> kept = filterSources(sources, text.modifiers, to, mover);
            if (kept.size() != 1) return std::nullopt;
            return chosen.at(sources.indexOf(kept.first()));
        }
    }

    // 盤上の同じ駒が動けないときは「打」を省ける
    if (isPromoted(text.piece) || text.promote.value_or(false)) return std::nullopt;
    for (const UsiMove& move : moves) {
        if (move.isDrop() && move.to == to && move.drop == text.piece) return move;
    }
    return std::nullopt;
}

/// 指定局面で移動先 to へ動かせる同じ駒種（盤上駒）の移動元を O(1) 逆引き利きで列挙する
QList<BoardSquare> findCandidateSources(const fmv::EnginePosition& pos, Turn mover,
                                        BoardSquare to, PieceKind movingKind, bool legalOnly)
{
    QList<BoardSquare> sources;
    if (!to.isValid()) return sources;
    const fmv::Square toSq = fmv::toSquare(to.file - 1, to.rank - 1);
    if (pos.colorOcc[turnIndex(mover)].test(toSq)) return sources;

    fmv::Bitboard81 attackers = fmv::attackersTo(pos, toSq, mover);
    while (attackers.any()) {
        const fmv::Square fromSq = attackers.popFirst();
        const Piece piece = pos.board[fromSq];
        if (piece == Piece::None || pieceKind(piece) != movingKind) continue;
        if (legalOnly) {
            fmv::Move cand;
            cand.kind = fmv::MoveKind::Board;
            cand.from = fromSq;
            cand.to = toSq;
            cand.piece = movingKind;
            cand.promote = false;
            const LegalMoveStatus st = fmv::LegalCore::checkMoveVariants(pos, mover, cand);
            if (!st.nonPromotingMoveExists && !st.promotingMoveExists) continue;
        }
        sources.append(BoardSquare{fmv::squareFile(fromSq) + 1, fmv::squareRank(fromSq) + 1});
    }
    return sources;
}

/// EngineMoveValidator::pseudoLegalMoves に含まれる手か O(1) で判定する（全生成なし）
bool isPseudoLegalMove(const fmv::EnginePosition& pos, Turn mover, const UsiMove& move)
{
    if (!move.isValid()) return false;
    const std::size_t ci = turnIndex(mover);
    const fmv::Square toSq = fmv::toSquare(move.to.file - 1, move.to.rank - 1);
    if (move.isDrop()) {
        const PieceKind kind = pieceKind(move.drop);
        return !move.promote && isDropKind(kind)
               && pos.hand[ci][static_cast<std::size_t>(kind)] > 0
               && !pos.occupied.test(toSq);
    }
    const fmv::Square fromSq = fmv::toSquare(move.from.file - 1, move.from.rank - 1);
    if (pos.colorOcc[ci].test(toSq) || !pos.colorOcc[ci].test(fromSq)) return false;
    const Piece boardPiece = pos.board[fromSq];
    if (boardPiece == Piece::None) return false;
    if (!fmv::pieceAttacksSquare(pos, mover, pieceKind(boardPiece), fromSq, toSq)) return false;
    if (move.promote && !PieceRules::couldPromote(boardPiece, move.from.rank, move.to.rank)) return false;
    return true;
}

Ki2MoveNotation::Annotation buildAnnotation(const QList<BoardSquare>& sources, Turn mover,
                                            const UsiMove& move, Piece moving)
{
    Ki2MoveNotation::Annotation annotation;
    annotation.sources = sources;
    if (move.isDrop()) {
        if (!sources.isEmpty()) annotation.modifiers = QStringLiteral("打");
    } else {
        annotation.modifiers = modifierFor(sources, move.from, move.to, moving, mover);
    }
    return annotation;
}

/// 逆引き利きで得た候補移動元と駒打ちから、指定の KI2 指し手を高速解決する（全合法手生成を行わない）
std::optional<UsiMove> resolveWithTargetedCandidates(const EngineMoveValidator::Context& position,
                                                     const KifMoveGrammar::MoveText& text,
                                                     BoardSquare to, Turn mover,
                                                     bool legalOnly, bool& hasAmbiguousBoardSources)
{
    hasAmbiguousBoardSources = false;
    const fmv::EnginePosition& pos = position.pos;
    const PieceKind kind = pieceKind(text.piece);
    const fmv::Square toSq = fmv::toSquare(to.file - 1, to.rank - 1);

    if (!text.drop) {
        QList<BoardSquare> sources;
        QList<UsiMove> chosen;
        if (!pos.colorOcc[turnIndex(mover)].test(toSq)) {
            fmv::Bitboard81 attackers = fmv::attackersTo(pos, toSq, mover);
            while (attackers.any()) {
                const fmv::Square fromSq = attackers.popFirst();
                const Piece piece = pos.board[fromSq];
                if (piece == Piece::None || pieceKind(piece) != kind) continue;
                const BoardSquare from{fmv::squareFile(fromSq) + 1, fmv::squareRank(fromSq) + 1};
                bool nonPromOk = false;
                bool promOk = false;
                if (legalOnly) {
                    fmv::Move cand;
                    cand.kind = fmv::MoveKind::Board;
                    cand.from = fromSq;
                    cand.to = toSq;
                    cand.piece = kind;
                    cand.promote = false;
                    const LegalMoveStatus st = fmv::LegalCore::checkMoveVariants(pos, mover, cand);
                    nonPromOk = st.nonPromotingMoveExists;
                    promOk = st.promotingMoveExists;
                } else {
                    nonPromOk = true;
                    promOk = PieceRules::couldPromote(piece, from.rank, to.rank);
                }
                if (text.promote) {
                    if (*text.promote ? !promOk : !nonPromOk) continue;
                    UsiMove m;
                    m.from = from;
                    m.to = to;
                    m.promote = *text.promote;
                    sources.append(from);
                    chosen.append(m);
                } else if (nonPromOk || promOk) {
                    UsiMove m;
                    m.from = from;
                    m.to = to;
                    // 成・不成を書いていなければ不成の手（成るしかない手は成る手）
                    m.promote = !nonPromOk;
                    sources.append(from);
                    chosen.append(m);
                }
            }
        }
        if (!sources.isEmpty()) {
            const QList<BoardSquare> kept = filterSources(sources, text.modifiers, to, mover);
            if (kept.size() == 1) return chosen.at(sources.indexOf(kept.first()));
            hasAmbiguousBoardSources = true;
            return std::nullopt;
        }
    }

    // 盤上の同じ駒が動けないときは「打」を省ける
    if (isPromoted(text.piece) || text.promote.value_or(false)) return std::nullopt;
    UsiMove dropMove;
    dropMove.to = to;
    dropMove.drop = text.piece;
    if (legalOnly) {
        if (EngineMoveValidator::legalStatus(position, dropMove).nonPromotingMoveExists) return dropMove;
    } else {
        if (isPseudoLegalMove(pos, mover, dropMove)) return dropMove;
    }
    return std::nullopt;
}

} // namespace

namespace Ki2MoveNotation {

std::optional<UsiMove> resolve(const KifMoveGrammar::MoveText& text, const Position& board, Turn mover,
                               BoardSquare previousTo)
{
    const BoardSquare to = text.sameAsPrevious ? previousTo : text.to;
    if (!to.isValid() || text.piece == Piece::None) return std::nullopt;

    const auto position = EngineMoveValidator::load(board, mover);
    bool ambiguous = false;
    if (const auto legal = resolveWithTargetedCandidates(position, text, to, mover, /*legalOnly=*/true, ambiguous)) {
        return legal;
    }
    // 合法手で決まらないのは、反則手を書いた棋譜。駒の動きだけで決める。
    bool pseudoAmbiguous = false;
    if (const auto pseudo =
            resolveWithTargetedCandidates(position, text, to, mover, /*legalOnly=*/false, pseudoAmbiguous)) {
        return pseudo;
    }
    // 複数の移動元が残る場合には、別の手を推測して補わない。
    if (pseudoAmbiguous) return std::nullopt;
    if (!findCandidateSources(position.pos, mover, to, pieceKind(text.piece), /*legalOnly=*/false).isEmpty()) {
        return std::nullopt;
    }

    // 飛び越しの反則手も、駒の動く向きと修飾語から移動元が1つなら再現する（O(1) 非遮蔽利き表）。
    const fmv::Square toSq = fmv::toSquare(to.file - 1, to.rank - 1);
    QList<UsiMove> unblocked;
    for (int rank = 1; rank <= 9; ++rank) {
        for (int file = 1; file <= 9; ++file) {
            const BoardSquare from{file, rank};
            if (from == to) continue;
            const Piece piece = board.pieceAt(from);
            if (piece == Piece::None || pieceSide(piece) != mover || toBlack(piece) != text.piece) continue;
            const fmv::Square fromSq = fmv::toSquare(file - 1, rank - 1);
            if (!fmv::pieceAttacksSquareUnblocked(mover, pieceKind(piece), fromSq, toSq)) continue;
            UsiMove base;
            base.from = from;
            base.to = to;
            base.promote = false;
            unblocked.append(base);
            if (PieceRules::couldPromote(piece, from.rank, to.rank)) {
                base.promote = true;
                unblocked.append(base);
            }
        }
    }
    if (!unblocked.isEmpty()) return resolveAmong(unblocked, text, board, to, mover);

    // 盤上の駒が動く手でなければ、省略された「打」を復元する。持駒不足も棋譜には残す。
    // 「成」「不成」は盤上の駒が動く手にだけ付くので、付いていれば打に読み替えない
    if (text.modifiers.isEmpty() && !isPromoted(text.piece) && text.piece != Piece::BlackKing
        && !text.promote.has_value() && board.pieceAt(to) == Piece::None) {
        UsiMove move;
        move.to = to;
        move.drop = text.piece;
        return move;
    }
    return std::nullopt;
}

Annotation annotate(const Position& board, Turn mover, const UsiMove& move)
{
    const Piece moving = move.isDrop() ? move.drop : toBlack(board.pieceAt(move.from));
    if (moving == Piece::None || !move.to.isValid()) return {};

    // 表示用の候補は合法手から選び、反則手は駒の動きだけで区別する（O(1) 逆引き利き）。
    const auto position = EngineMoveValidator::load(board, mover);
    const bool legalOnly = EngineMoveValidator::isLegal(position, move);
    const QList<BoardSquare> sources =
        findCandidateSources(position.pos, mover, move.to, pieceKind(moving), legalOnly);
    return buildAnnotation(sources, mover, move, moving);
}

QString format(const Position& board, Turn mover, const UsiMove& move, BoardSquare previousTo)
{
    const Piece moving = move.isDrop() ? move.drop : board.pieceAt(move.from);
    KifMoveText::Notes notes;
    // ファイルには、ピンの合法性を判定しない読み手でも移動元が一意になる修飾語を付ける。
    // 特に駒打ちは「打」を省くと、ピンされた盤上の駒を動かした手と誤読される。
    const auto position = EngineMoveValidator::load(board, mover);
    const Piece blackMoving = toBlack(moving);
    const QList<BoardSquare> sources =
        (blackMoving != Piece::None && move.to.isValid())
            ? findCandidateSources(position.pos, mover, move.to, pieceKind(blackMoving), /*legalOnly=*/false)
            : QList<BoardSquare>{};
    notes.modifier = buildAnnotation(sources, mover, move, blackMoving).modifiers;
    notes.declinedPromotion = KifMoveText::couldPromote(moving, move);
    notes.withoutSource = true;
    notes.dropMarkFromModifier = true;
    if (!isPseudoLegalMove(position.pos, mover, move)) {
        // 持駒不足・駒の飛び越しなど、反則手を局面から逆算できないときは移動元や「打」を残す。
        notes.withoutSource = false;
        notes.dropMarkFromModifier = false;
    }
    return KifMoveText::format(mover, moving, move, previousTo, notes);
}

std::optional<UsiMove> resolveMove(const KifMoveGrammar::MoveText& text, const Position& board, Turn mover,
                                   BoardSquare previousTo)
{
    const BoardSquare to = text.sameAsPrevious ? previousTo : text.to;
    if (!to.isValid()) return std::nullopt;
    UsiMove move;
    move.to = to;
    if (text.drop) {
        // 打てるのは玉以外の生駒
        if (isPromoted(text.piece) || text.piece == Piece::BlackKing) return std::nullopt;
        move.drop = text.piece;
        return move;
    }
    if (text.from) {
        move.from = *text.from;
        move.promote = text.promote.value_or(false);
        return move;
    }
    return resolve(text, board, mover, previousTo);
}

} // namespace Ki2MoveNotation
