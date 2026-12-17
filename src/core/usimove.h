#ifndef USIMOVE_H
#define USIMOVE_H

/// @file usimove.h
/// @brief USI 形式と1対1に対応する指し手の値型（ヘッダーだけで完結する。盤・棋譜・エンジンの各層で使う）

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringView>
#include <optional>

#include "shogitypes.h"

/// 盤上のマス。筋・段とも1〜9で、0 は「なし」を表す
struct BoardSquare {
    int file = 0;
    int rank = 0;

    constexpr bool isValid() const { return file >= 1 && file <= 9 && rank >= 1 && rank <= 9; }

    friend constexpr bool operator==(BoardSquare a, BoardSquare b) { return a.file == b.file && a.rank == b.rank; }
    friend constexpr bool operator!=(BoardSquare a, BoardSquare b) { return !(a == b); }
};

/**
 * @brief USI の指し手（"7g7f"・"8h2b+"・"P*5e"）と1対1に対応する値
 *
 * 動かす駒・取る駒は持たない（局面から決まる）。成るかどうかも指し手の一部として持ち、
 * 盤やゲーム制御の状態（共有の成りフラグなど）に頼らない。
 */
struct UsiMove {
    BoardSquare from;          ///< 移動元（駒打ちでは無効）
    BoardSquare to;            ///< 移動先
    Piece drop = Piece::None;  ///< 駒打ちの駒（先手の生駒で表す。盤上の移動では None）
    bool promote = false;      ///< 成る

    bool isDrop() const { return drop != Piece::None; }

    /// 盤上の移動なら移動元・移動先が盤上にあり、駒打ちなら打てる駒種で成らない
    inline bool isValid() const;

    /// 指す側の色にした駒打ちの駒
    Piece dropPieceFor(Turn mover) const { return mover == Turn::Black ? drop : toWhite(drop); }

    /// USI 文字列を読む。前後の空白は無視する。形式が違えば nullopt
    static inline std::optional<UsiMove> parse(QStringView text);
    /// USI の ASCII バイト列を読む。前後の ASCII 空白は無視する。形式が違えば nullopt
    static inline std::optional<UsiMove> parseBytes(QByteArrayView text);
    /// 正しいと分かっている USI の文字列から作る（読めなければ無効な指し手）
    static UsiMove fromString(QStringView text) { return parse(text).value_or(UsiMove{}); }
    /// USI の指し手の書き方どおりの文字列か（前後の空白・小文字の駒打ちを認めない。受信行や局面集の語を見分ける）
    static inline bool isExact(QStringView text);

    /// USI 文字列にする（無効な指し手は空文字列）
    inline QString toString() const;
    /// USI の ASCII バイト列として out 末尾に追記する（無効な指し手は何もしない）
    inline void appendBytes(QByteArray& out) const;

    friend bool operator==(const UsiMove& a, const UsiMove& b)
    {
        return a.from == b.from && a.to == b.to && a.drop == b.drop && a.promote == b.promote;
    }
    friend bool operator!=(const UsiMove& a, const UsiMove& b) { return !(a == b); }
};

namespace UsiNotation {

/// USI のマス（"7g" など）を読む
inline std::optional<BoardSquare> parseSquare(QStringView text)
{
    if (text.size() != 2) return std::nullopt;
    const char16_t file = text.at(0).unicode();
    const char16_t rank = text.at(1).unicode();
    if (file < u'1' || file > u'9' || rank < u'a' || rank > u'i') return std::nullopt;
    return BoardSquare{file - u'0', rank - u'a' + 1};
}

/// USI のマスの表記にする（無効なマスは空文字列）
inline QString squareText(BoardSquare square)
{
    if (!square.isValid()) return {};
    return QString(QChar(u'0' + square.file)) + QChar(u'a' + square.rank - 1);
}

/// USI のマス（"7g" など）を ASCII バイト列から読む
inline std::optional<BoardSquare> parseSquareBytes(QByteArrayView text) noexcept
{
    if (text.size() != 2) return std::nullopt;
    const char file = text.at(0);
    const char rank = text.at(1);
    if (file < '1' || file > '9' || rank < 'a' || rank > 'i') return std::nullopt;
    return BoardSquare{file - '0', rank - 'a' + 1};
}

/// USI の駒打ちの ASCII 駒文字（PLNSGBR、大小文字を問わない）を先手の生駒にする
constexpr Piece dropPieceFromAscii(char ch) noexcept
{
    const Piece piece = toBlack(asciiToPiece(ch));
    return (piece == Piece::None || pieceKind(piece) == PieceKind::King) ? Piece::None : piece;
}

/// USI の駒打ちの駒文字（PLNSGBR、大小文字を問わない）を先手の生駒にする
inline Piece dropPieceFromChar(QChar ch)
{
    const char16_t u = ch.unicode();
    return u <= 0x7Fu ? dropPieceFromAscii(static_cast<char>(u)) : Piece::None;
}

} // namespace UsiNotation

bool UsiMove::isValid() const
{
    if (!to.isValid()) return false;
    if (isDrop()) return !promote && isBlackPiece(drop) && pieceKind(drop) <= PieceKind::Rook;
    return from.isValid() && from != to;
}

std::optional<UsiMove> UsiMove::parse(QStringView text)
{
    text = text.trimmed();
    UsiMove move;
    if (text.size() == 4 && text.at(1) == QLatin1Char('*')) {
        move.drop = UsiNotation::dropPieceFromChar(text.at(0));
        const auto to = UsiNotation::parseSquare(text.mid(2, 2));
        if (move.drop == Piece::None || !to) return std::nullopt;
        move.to = *to;
        return move;
    }
    if (text.size() != 4 && text.size() != 5) return std::nullopt;
    if (text.size() == 5 && text.at(4) != QLatin1Char('+')) return std::nullopt;
    const auto from = UsiNotation::parseSquare(text.mid(0, 2));
    const auto to = UsiNotation::parseSquare(text.mid(2, 2));
    if (!from || !to || *from == *to) return std::nullopt;
    move.from = *from;
    move.to = *to;
    move.promote = (text.size() == 5);
    return move;
}

std::optional<UsiMove> UsiMove::parseBytes(QByteArrayView text)
{
    text = text.trimmed();
    UsiMove move;
    if (text.size() == 4 && text.at(1) == '*') {
        move.drop = UsiNotation::dropPieceFromAscii(text.at(0));
        const auto to = UsiNotation::parseSquareBytes(text.sliced(2, 2));
        if (move.drop == Piece::None || !to) return std::nullopt;
        move.to = *to;
        return move;
    }
    if (text.size() != 4 && text.size() != 5) return std::nullopt;
    if (text.size() == 5 && text.at(4) != '+') return std::nullopt;
    const auto from = UsiNotation::parseSquareBytes(text.sliced(0, 2));
    const auto to = UsiNotation::parseSquareBytes(text.sliced(2, 2));
    if (!from || !to || *from == *to) return std::nullopt;
    move.from = *from;
    move.to = *to;
    move.promote = (text.size() == 5);
    return move;
}

bool UsiMove::isExact(QStringView text)
{
    if (text.size() == 4 && text.at(1) == QLatin1Char('*')) {
        const char16_t u = text.at(0).unicode();
        if (u < u'A' || u > u'Z') return false;
        const Piece dropped = UsiNotation::dropPieceFromAscii(static_cast<char>(u));
        if (dropped == Piece::None) return false;
        const auto to = UsiNotation::parseSquare(text.sliced(2, 2));
        return to.has_value();
    }
    if (text.size() != 4 && text.size() != 5) return false;
    if (text.size() == 5 && text.at(4) != QLatin1Char('+')) return false;
    const auto from = UsiNotation::parseSquare(text.sliced(0, 2));
    const auto to = UsiNotation::parseSquare(text.sliced(2, 2));
    return from.has_value() && to.has_value() && *from != *to;
}

QString UsiMove::toString() const
{
    if (!isValid()) return {};
    QChar buf[5];
    qsizetype len = 4;
    if (isDrop()) {
        buf[0] = pieceLetter(drop);
        buf[1] = QLatin1Char('*');
    } else {
        buf[0] = QChar(u'0' + from.file);
        buf[1] = QChar(u'a' + from.rank - 1);
    }
    buf[2] = QChar(u'0' + to.file);
    buf[3] = QChar(u'a' + to.rank - 1);
    if (promote) {
        buf[4] = QLatin1Char('+');
        len = 5;
    }
    return QString(buf, len);
}

void UsiMove::appendBytes(QByteArray& out) const
{
    if (!isValid()) return;
    if (isDrop()) {
        out += pieceAsciiLetter(drop);
        out += '*';
    } else {
        out += static_cast<char>('0' + from.file);
        out += static_cast<char>('a' + from.rank - 1);
    }
    out += static_cast<char>('0' + to.file);
    out += static_cast<char>('a' + to.rank - 1);
    if (promote) out += '+';
}

#endif // USIMOVE_H
