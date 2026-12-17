/// @file shogiposition.cpp
/// @brief 局面の値（SFEN の読み書き・指し手の適用）の実装

#include "shogiposition.h"

#include <QCoreApplication>
#include <limits>

#include "piecerules.h"

namespace {

QString translated(const char* text)
{
    // 以前は ShogiBoard が出していた文言なので、同じ文脈の訳を使う
    return QCoreApplication::translate("ShogiBoard", text);
}

/// 1 文字を ASCII 範囲の値として取り出す（ASCII 外は -1）
constexpr int asciiCode(QChar ch) noexcept
{
    const char16_t u = ch.unicode();
    return u <= 0x7Fu ? static_cast<int>(u) : -1;
}

constexpr int asciiCode(char ch) noexcept
{
    const auto u = static_cast<unsigned char>(ch);
    return u <= 0x7Fu ? static_cast<int>(u) : -1;
}

/// 盤の欄の1駒（"+P" などの成駒を含む）。駒でない文字は None
template <typename View>
Piece readBoardPiece(View field, qsizetype& pos) noexcept
{
    const int c = asciiCode(field.at(pos++));
    if (c < 0) return Piece::None;
    if (c != '+') return asciiToPiece(static_cast<char>(c));
    if (pos >= field.size()) return Piece::None;
    // 成れる駒（歩・香・桂・銀・角・飛）だけに "+" を付けられる
    const int next = asciiCode(field.at(pos++));
    if (next < 0) return Piece::None;
    const Piece base = asciiToPiece(static_cast<char>(next));
    return isPromotable(base) ? promote(base) : Piece::None;
}

template <typename View>
bool parseBoardAndHands(View board, View turn, View hands, int moveNumber,
                        Position& out, Position::SfenError& errorKind) noexcept
{
    if (turn.size() != 1) {
        errorKind = Position::SfenError::InvalidTurn;
        return false;
    }
    const int turnCode = asciiCode(turn.at(0));
    if (turnCode != 'b' && turnCode != 'w') {
        errorKind = Position::SfenError::InvalidTurn;
        return false;
    }

    Position position;
    position.setSideToMove(turnCode == 'b' ? Turn::Black : Turn::White);
    position.setMoveNumber(moveNumber);

    // 盤（9段を "/" で区切り、各段は9筋から1筋へ。数字は空きマスの数）
    qsizetype pos = 0;
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        if (rank > 1) {
            if (pos >= board.size() || asciiCode(board.at(pos)) != '/') {
                errorKind = Position::SfenError::InvalidBoard;
                return false;
            }
            ++pos;
        }
        int file = Position::kFiles;
        while (pos < board.size() && asciiCode(board.at(pos)) != '/') {
            const int ch = asciiCode(board.at(pos));
            if (ch >= '1' && ch <= '9') {
                const int empty = ch - '0';
                if (empty > file) {
                    errorKind = Position::SfenError::InvalidBoard;
                    return false;
                }
                file -= empty;
                ++pos;
                continue;
            }
            const Piece piece = readBoardPiece(board, pos);
            if (piece == Piece::None || file < 1 || PieceRules::isDeadSquare(piece, rank)) {
                errorKind = Position::SfenError::InvalidBoard;
                return false;
            }
            position.setPieceAt({file, rank}, piece);
            --file;
        }
        if (file != 0) {
            errorKind = Position::SfenError::InvalidBoard;
            return false;
        }
    }
    if (pos != board.size()) {
        errorKind = Position::SfenError::InvalidBoard;
        return false;
    }

    // 持ち駒（"-" はなし。駒の前の1〜2桁の数字は枚数で、同じ駒が何度出ても足す）。
    // 枚数は ASCII の数字で、0 から始まらない（全角の数字・「0P」「01P」は読まない。詰将棋の判定器と同じ規則にして、
    // 問題一覧が読めて対局が読めない局面を作らない）
    const auto isAsciiDigit = [](int code) noexcept { return code >= '0' && code <= '9'; };
    const bool isDash = (hands.size() == 1 && asciiCode(hands.at(0)) == '-');
    if (!isDash) {
        if (hands.isEmpty()) {
            errorKind = Position::SfenError::InvalidHands;
            return false;
        }
        for (qsizetype i = 0; i < hands.size();) {
            int number = 1;
            const int c0 = asciiCode(hands.at(i));
            if (isAsciiDigit(c0)) {
                if (c0 == '0') {
                    errorKind = Position::SfenError::InvalidHands;
                    return false;
                }
                number = c0 - '0';
                ++i;
                if (i < hands.size()) {
                    const int c1 = asciiCode(hands.at(i));
                    if (isAsciiDigit(c1)) {
                        number = number * 10 + (c1 - '0');
                        ++i;
                    }
                }
            }
            const int pcCode = i < hands.size() ? asciiCode(hands.at(i)) : -1;
            const Piece piece = pcCode >= 0 ? asciiToPiece(static_cast<char>(pcCode)) : Piece::None;
            // 持駒に玉は書けない（handsSfen は書かず、局面編集でも持ち駒にできない）
            if (piece == Piece::None || pieceKind(piece) == PieceKind::King) {
                errorKind = Position::SfenError::InvalidHands;
                return false;
            }
            // 同じ駒を何度書いても、SFEN に書き戻せる枚数まで（それより多い局面は読み直せない）
            if (position.handCount(piece) + number > Position::kMaxHandCount) {
                errorKind = Position::SfenError::InvalidHands;
                return false;
            }
            position.addToHand(piece, number);
            ++i;
        }
    }

    out = position;
    errorKind = Position::SfenError::None;
    return true;
}

QString sfenErrorMessage(Position::SfenError kind, const QString& shown)
{
    if (kind == Position::SfenError::InvalidHands) {
        return translated(QT_TRANSLATE_NOOP("ShogiBoard", "SFEN piece stand parse error: %1")).arg(shown);
    }
    return translated(QT_TRANSLATE_NOOP("ShogiBoard", "SFEN board parse error: %1")).arg(shown);
}

} // namespace

Position::Position()
{
    m_squares.fill(Piece::None);
}

Position Position::hirate()
{
    static const Position kHirate = *fromSfen(hirateSfen());
    return kHirate;
}

// ============================================================
// SFEN の読み込み
// ============================================================

std::optional<Position> Position::fromSfen(QStringView sfen, QString* error, SfenError* errorKind)
{
    if (errorKind) *errorKind = SfenError::None;
    const auto fail = [&](SfenError kind) -> std::optional<Position> {
        if (errorKind) *errorKind = kind;
        if (error) *error = sfenErrorMessage(kind, sfen.left(80).toString());
        return std::nullopt;
    };

    // 4つの欄（盤・手番・持ち駒・手数）
    std::array<QStringView, 4> fields;
    qsizetype count = 0;
    qsizetype start = 0;
    while (true) {
        const qsizetype space = sfen.indexOf(QLatin1Char(' '), start);
        const qsizetype end = space < 0 ? sfen.size() : space;
        if (count < 4) fields[static_cast<size_t>(count)] = sfen.sliced(start, end - start);
        ++count;
        if (space < 0) break;
        start = space + 1;
    }
    if (count != 4) return fail(SfenError::FieldCount);
    if (fields[1] != u"b" && fields[1] != u"w") return fail(SfenError::InvalidTurn);
    bool ok = false;
    const int moveNumber = fields[3].toInt(&ok);
    if (!ok || moveNumber <= 0 || moveNumber > kMaxMoveNumber) return fail(SfenError::InvalidMoveNumber);

    Position position;
    SfenError kind = SfenError::None;
    if (!parseBoardAndHands(fields[0], fields[1], fields[2], moveNumber, position, kind)) {
        return fail(kind);
    }
    return position;
}

std::optional<Position> Position::fromSfenKeyBytes(QByteArrayView sfenKey, QString* error, SfenError* errorKind)
{
    if (errorKind) *errorKind = SfenError::None;
    const auto fail = [&](SfenError kind) -> std::optional<Position> {
        if (errorKind) *errorKind = kind;
        if (error) {
            *error = sfenErrorMessage(kind, QString::fromUtf8(sfenKey.left(80)));
        }
        return std::nullopt;
    };

    qsizetype i = 0;
    const qsizetype n = sfenKey.size();
    const auto nextToken = [&]() -> QByteArrayView {
        while (i < n && sfenKey.at(i) == ' ') ++i;
        const qsizetype start = i;
        while (i < n && sfenKey.at(i) != ' ') ++i;
        return sfenKey.sliced(start, i - start);
    };
    const QByteArrayView boardToken = nextToken();
    const QByteArrayView turnToken = nextToken();
    const QByteArrayView handToken = nextToken();
    if (boardToken.isEmpty() || turnToken.isEmpty() || handToken.isEmpty()) {
        return fail(SfenError::FieldCount);
    }

    Position position;
    SfenError kind = SfenError::None;
    if (!parseBoardAndHands(boardToken, turnToken, handToken, 1, position, kind)) {
        return fail(kind);
    }
    return position;
}

bool Position::assignSfen(QStringView sfen, QString* error)
{
    std::optional<Position> parsed = fromSfen(sfen, error);
    if (!parsed) return false;
    *this = *parsed;
    return true;
}

QString Position::sfenAfter(QStringView sfen, QStringView usiMove)
{
    std::optional<Position> position = fromSfen(sfen);
    const std::optional<UsiMove> move = UsiMove::parse(usiMove);
    if (!position || !move || !position->apply(*move, DropRule::Lenient)) return {};
    return position->toSfen();
}

// ============================================================
// SFEN の書き出し
// ============================================================

namespace {

void appendBoardSfenTo(const Position& pos, QString& out)
{
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        if (rank > 1) out.append(QLatin1Char('/'));
        int empty = 0;
        for (int file = Position::kFiles; file >= 1; --file) {
            const Piece piece = pos.pieceAt(file, rank);
            if (piece == Piece::None) {
                ++empty;
                continue;
            }
            if (empty > 0) {
                out.append(QChar(u'0' + empty));
                empty = 0;
            }
            if (isPromoted(piece)) out.append(QLatin1Char('+'));
            out.append(pieceLetter(piece));
        }
        if (empty > 0) out.append(QChar(u'0' + empty));
    }
}

void appendPositiveInt(QString& out, int value)
{
    QChar digits[12];
    int n = 0;
    int v = value;
    do {
        digits[n++] = QChar(u'0' + (v % 10));
        v /= 10;
    } while (v > 0);
    while (n > 0) out.append(digits[--n]);
}

void appendHandsSfenTo(const Position& pos, QString& out)
{
    const qsizetype startSize = out.size();
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (const PieceKind kind : PieceRules::kHandOrder) {
            const Piece piece = makePiece(side, kind);
            const int count = pos.handCount(piece);
            if (count <= 0) continue;
            if (count > 1) appendPositiveInt(out, count);
            out.append(pieceLetter(piece));
        }
    }
    if (out.size() == startSize) out.append(QLatin1Char('-'));
}

} // namespace

QString Position::boardSfen() const
{
    QString text;
    text.reserve(96);
    appendBoardSfenTo(*this, text);
    return text;
}

QString Position::handsSfen() const
{
    QString text;
    text.reserve(24);
    appendHandsSfenTo(*this, text);
    return text;
}

QString Position::toSfen() const
{
    return toSfen(m_sideToMove, m_moveNumber);
}

QString Position::toSfen(Turn side, int moveNumber) const
{
    QString text;
    text.reserve(116);
    appendBoardSfenTo(*this, text);
    text.append(side == Turn::Black ? QLatin1String(" b ") : QLatin1String(" w "));
    appendHandsSfenTo(*this, text);
    text.append(QLatin1Char(' '));
    if (moveNumber >= 0) {
        appendPositiveInt(text, moveNumber);
    } else {
        text.append(QString::number(moveNumber));
    }
    return text;
}

QString Position::positionKey() const
{
    QString text;
    text.reserve(108);
    appendBoardSfenTo(*this, text);
    text.append(m_sideToMove == Turn::Black ? QLatin1String(" b ") : QLatin1String(" w "));
    appendHandsSfenTo(*this, text);
    return text;
}

void Position::appendPositionKeyUtf8(QByteArray& out) const
{
    out.reserve(out.size() + 104);
    for (int rank = 1; rank <= kRanks; ++rank) {
        if (rank > 1) out += '/';
        int empty = 0;
        for (int file = kFiles; file >= 1; --file) {
            const Piece piece = pieceAt(file, rank);
            if (piece == Piece::None) {
                ++empty;
                continue;
            }
            if (empty > 0) {
                out += static_cast<char>('0' + empty);
                empty = 0;
            }
            if (isPromoted(piece)) out += '+';
            out += pieceAsciiLetter(piece);
        }
        if (empty > 0) out += static_cast<char>('0' + empty);
    }

    out += (m_sideToMove == Turn::Black) ? " b " : " w ";

    bool anyHand = false;
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (const PieceKind kind : PieceRules::kHandOrder) {
            const Piece piece = makePiece(side, kind);
            const int count = handCount(piece);
            if (count <= 0) continue;
            anyHand = true;
            if (count >= 10) out += static_cast<char>('0' + (count / 10));
            if (count > 1) out += static_cast<char>('0' + (count % 10));
            out += pieceAsciiLetter(piece);
        }
    }
    if (!anyHand) out += '-';
}

// ============================================================
// 盤と持ち駒
// ============================================================

Piece Position::pieceAt(BoardSquare square) const
{
    const int index = indexOf(square);
    return index < 0 ? Piece::None : m_squares[static_cast<size_t>(index)];
}

void Position::setPieceAt(BoardSquare square, Piece piece)
{
    const int index = indexOf(square);
    if (index >= 0) m_squares[static_cast<size_t>(index)] = piece;
}

int Position::countOnBoard(Piece piece) const
{
    int count = 0;
    for (const Piece square : m_squares) count += square == piece ? 1 : 0;
    return count;
}

bool Position::hasPawnOnFile(Turn side, int file, int exceptRank) const
{
    if (file < 1 || file > kFiles) return false;
    const Piece pawn = makePiece(side, PieceKind::Pawn);
    for (int rank = 1; rank <= kRanks; ++rank) {
        if (rank != exceptRank && pieceAt(file, rank) == pawn) return true;
    }
    return false;
}

int Position::handSlot(Piece piece)
{
    if (piece == Piece::None) return -1;
    const Piece base = demote(piece);
    return (isWhitePiece(base) ? kHandKindCount : 0) + static_cast<int>(pieceKind(base));
}

int Position::handCount(Piece piece) const
{
    const int slot = handSlot(piece);
    return slot < 0 ? 0 : m_hands[static_cast<size_t>(slot)];
}

void Position::setHandCount(Piece piece, int count)
{
    const int slot = handSlot(piece);
    if (slot >= 0) m_hands[static_cast<size_t>(slot)] = qBound(0, count, kMaxHandCount);
}

void Position::addToHand(Piece piece, int count)
{
    // 枚数は kMaxHandCount で頭打ちにする（局面図の「歩2147483647」などで桁あふれさせない）
    const int slot = handSlot(piece);
    if (slot >= 0 && count > 0) {
        int& hand = m_hands[static_cast<size_t>(slot)];
        hand = qMin(kMaxHandCount, hand + qMin(count, kMaxHandCount));
    }
}

bool Position::takeFromHand(Piece piece)
{
    const int slot = handSlot(piece);
    if (slot < 0 || m_hands[static_cast<size_t>(slot)] <= 0) return false;
    --m_hands[static_cast<size_t>(slot)];
    return true;
}

bool Position::handsEmpty() const
{
    for (const int count : m_hands) {
        if (count > 0) return false;
    }
    return true;
}

QMap<Piece, int> Position::pieceBox() const
{
    QMap<Piece, int> counts;
    for (int kind = 0; kind < kHandKindCount; ++kind) {
        const PieceKind pieceKind = static_cast<PieceKind>(kind);
        counts.insert(makePiece(Turn::Black, pieceKind), PieceRules::setCount(pieceKind));
    }
    // SFENに駒箱は含めない。局面から求めるので、編集の再開・棋譜読込でも失われない。
    for (const Piece piece : m_squares) {
        if (piece != Piece::None) --counts[toBlack(demote(piece))];
    }
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (int kind = 0; kind < kHandKindCount; ++kind) {
            const Piece piece = makePiece(side, static_cast<PieceKind>(kind));
            counts[toBlack(piece)] -= handCount(piece);
        }
    }
    for (auto it = counts.begin(); it != counts.end(); ++it) it.value() = qMax(0, it.value());
    return counts;
}

// ============================================================
// 指し手
// ============================================================

ShogiMove Position::describe(const UsiMove& move) const
{
    const Piece moving = move.isDrop() ? move.dropPieceFor(m_sideToMove) : pieceAt(move.from);
    return ShogiMove(move, moving, move.isDrop() ? Piece::None : pieceAt(move.to));
}

Position::MoveMismatch Position::mismatchOf(const UsiMove& move, DropRule rule) const
{
    if (!move.isValid()) return MoveMismatch::InvalidMove;
    if (move.isDrop()) {
        if (rule == DropRule::Lenient) return MoveMismatch::None;
        if (handCount(move.dropPieceFor(m_sideToMove)) <= 0) return MoveMismatch::DropNotInHand;
        if (pieceAt(move.to) != Piece::None) return MoveMismatch::DropOnOccupied;
        return MoveMismatch::None;
    }
    const Piece moving = pieceAt(move.from);
    if (moving == Piece::None) return MoveMismatch::EmptySource;
    if (pieceSide(moving) != m_sideToMove) return MoveMismatch::OpponentPiece;
    const Piece captured = pieceAt(move.to);
    if (captured != Piece::None && pieceSide(captured) == m_sideToMove) return MoveMismatch::CapturesOwnPiece;
    return MoveMismatch::None;
}

bool Position::apply(const UsiMove& move, DropRule rule)
{
    if (!move.isValid()) return false;
    const Turn mover = m_sideToMove;
    if (move.isDrop()) {
        const Piece piece = move.dropPieceFor(mover);
        // 行き所のない段への駒打ちは、後で局面の文字列を読めなくなるので受け付けない（セキュリティ監査 V18）
        if (PieceRules::isDeadSquare(piece, move.to.rank)) return false;
        if (rule == DropRule::RequireHand) {
            if (pieceAt(move.to) != Piece::None || !takeFromHand(piece)) return false;
        } else {
            takeFromHand(piece);
        }
        setPieceAt(move.to, piece);
    } else {
        Piece moving = pieceAt(move.from);
        if (moving == Piece::None) return false;
        // 取った駒は、取られた駒の相手の持ち駒になる（駒の色は確かめない。合法かは呼び出し側が確かめる）
        const Piece captured = pieceAt(move.to);
        if (captured != Piece::None) addToHand(capturedToHand(captured));
        if (move.promote) moving = promote(moving);
        // 行き所のない段へ動いた歩・香・桂は成る（局面編集・反則手を含む棋譜でも同じ）
        if (PieceRules::isDeadSquare(moving, move.to.rank)) moving = promote(moving);
        setPieceAt(move.from, Piece::None);
        setPieceAt(move.to, moving);
    }
    m_sideToMove = opponent(mover);
    // 手数は読むときの上限（kMaxMoveNumber）を超えない。超えると、指した後の局面の文字列を読めなくなる
    if (m_moveNumber < kMaxMoveNumber) ++m_moveNumber;
    return true;
}
