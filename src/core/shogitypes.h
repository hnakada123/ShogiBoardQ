#ifndef SHOGITYPES_H
#define SHOGITYPES_H

/// @file shogitypes.h
/// @brief 将棋の基本型定義（手番enum、駒enum等）

#include <QString>
#include <QLatin1Char>
#include <QDebug>
#include <optional>
#include <cstdint>

/// 手番を表す型安全な列挙型
enum class Turn : std::uint8_t { Black = 0, White = 1 };

/// 相手の手番
constexpr Turn opponent(Turn t) noexcept { return t == Turn::Black ? Turn::White : Turn::Black; }

/// 配列添字としての手番（Black=0, White=1）
constexpr std::size_t turnIndex(Turn t) noexcept { return static_cast<std::size_t>(t); }

/// ログ出力用（"Black" / "White"）
inline QDebug operator<<(QDebug debug, Turn t)
{
    QDebugStateSaver saver(debug);
    return debug.nospace() << (t == Turn::Black ? "Black" : "White");
}

// ============================================================
// 駒型定義
// ============================================================

/**
 * @brief 駒の種類（色を持たない）
 *
 * 並びは合法手生成（fmv::PieceType）と同じ。生駒の8種（玉まで）の後に、成駒6種を元の駒と同じ順に置く。
 * 持ち駒の欄の番号は、生駒の種類の値（歩0〜玉7）をそのまま使う。
 */
enum class PieceKind : std::uint8_t {
    Pawn = 0, Lance, Knight, Silver, Gold, Bishop, Rook, King,
    ProPawn, ProLance, ProKnight, ProSilver, Horse, Dragon,
};
/// 駒の種類の数
inline constexpr int kPieceKindCount = 14;
/// 持ち駒として打てる生駒の種類の数（歩〜飛の7種。玉は含まない）
inline constexpr int kDropKindCount = 7;
/// 持ち駒の表の駒の種類の数（歩〜玉。玉は持ち駒にできず、盤の玉を取った局面と駒箱の枚数のために数える）
inline constexpr int kHandKindCount = 8;

/// 持ち駒として打てる駒の種類か（歩〜飛）
constexpr bool isDropKind(PieceKind kind) noexcept
{
    return static_cast<int>(kind) < kDropKindCount;
}

/// 成れる駒の種類か（歩・香・桂・銀・角・飛の生駒）
constexpr bool isPromotableKind(PieceKind kind) noexcept
{
    return kind <= PieceKind::Rook && kind != PieceKind::Gold;
}

/// 駒の種類を成る（成れない種類はそのまま返す）
constexpr PieceKind promotedKind(PieceKind kind) noexcept
{
    if (!isPromotableKind(kind)) return kind;
    return static_cast<PieceKind>(static_cast<std::uint8_t>(kind) + (kind <= PieceKind::Silver ? 8 : 7));
}

/// 成駒の種類を元に戻す（生駒はそのまま返す）
constexpr PieceKind demotedKind(PieceKind kind) noexcept
{
    if (kind < PieceKind::ProPawn) return kind;
    return static_cast<PieceKind>(static_cast<std::uint8_t>(kind) - (kind <= PieceKind::ProSilver ? 8 : 7));
}

/**
 * @brief 駒（色と種類）
 *
 * 値は「種類の値（PieceKind）＋ 後手なら 16」。成る・戻す・先後の反転は値の計算で行う。
 * None は駒のないマス。SFEN の文字との変換は charToPiece・pieceLetter・pieceSfen で行う。
 */
enum class Piece : std::uint8_t {
    // 先手
    BlackPawn = 0, BlackLance, BlackKnight, BlackSilver, BlackGold, BlackBishop, BlackRook, BlackKing,
    BlackPromotedPawn, BlackPromotedLance, BlackPromotedKnight, BlackPromotedSilver, BlackHorse, BlackDragon,
    // 後手
    WhitePawn = 16, WhiteLance, WhiteKnight, WhiteSilver, WhiteGold, WhiteBishop, WhiteRook, WhiteKing,
    WhitePromotedPawn, WhitePromotedLance, WhitePromotedKnight, WhitePromotedSilver, WhiteHorse, WhiteDragon,
    // 空
    None = 0xFF
};

namespace PieceCode {
inline constexpr std::uint8_t kWhiteBit = 16;   ///< 後手の駒の印
inline constexpr std::uint8_t kKindMask = 15;   ///< 種類の部分
inline constexpr std::uint8_t value(Piece p) { return static_cast<std::uint8_t>(p); }
} // namespace PieceCode

/// 色と種類から駒を作る
constexpr Piece makePiece(Turn side, PieceKind kind)
{
    return static_cast<Piece>(static_cast<std::uint8_t>(kind) | (side == Turn::White ? PieceCode::kWhiteBit : 0));
}

/// 駒の種類（None に対しては呼ばない）
constexpr PieceKind pieceKind(Piece p)
{
    return static_cast<PieceKind>(PieceCode::value(p) & PieceCode::kKindMask);
}

/// 先手の駒か判定
constexpr bool isBlackPiece(Piece p)
{
    return p != Piece::None && (PieceCode::value(p) & PieceCode::kWhiteBit) == 0;
}

/// 後手の駒か判定
constexpr bool isWhitePiece(Piece p)
{
    return p != Piece::None && (PieceCode::value(p) & PieceCode::kWhiteBit) != 0;
}

/// 駒の持ち主（None に対しては呼ばない）
constexpr Turn pieceSide(Piece p) { return isWhitePiece(p) ? Turn::White : Turn::Black; }

/// 成駒か判定
constexpr bool isPromoted(Piece p)
{
    return p != Piece::None && pieceKind(p) >= PieceKind::ProPawn;
}

/// 成れる駒か（歩・香・桂・銀・角・飛の生駒）
constexpr bool isPromotable(Piece p)
{
    if (p == Piece::None) return false;
    const PieceKind kind = pieceKind(p);
    return kind <= PieceKind::Rook && kind != PieceKind::Gold;
}

/// 駒を成る（成れない駒はそのまま返す）。歩〜銀は 8、角・飛は 7 先が成駒
constexpr Piece promote(Piece p)
{
    if (!isPromotable(p)) return p;
    return static_cast<Piece>(PieceCode::value(p) + (pieceKind(p) <= PieceKind::Silver ? 8 : 7));
}

/// 成駒を元に戻す（非成駒はそのまま返す）
constexpr Piece demote(Piece p)
{
    if (!isPromoted(p)) return p;
    return static_cast<Piece>(PieceCode::value(p) - (pieceKind(p) <= PieceKind::ProSilver ? 8 : 7));
}

/// 後手駒を先手駒に変換（成り状態を保持、先手駒・Noneはそのまま）
constexpr Piece toBlack(Piece p)
{
    return p == Piece::None ? p : static_cast<Piece>(PieceCode::value(p) & ~PieceCode::kWhiteBit);
}

/// 先手駒を後手駒に変換（成り状態を保持、後手駒・Noneはそのまま）
constexpr Piece toWhite(Piece p)
{
    return p == Piece::None ? p : static_cast<Piece>(PieceCode::value(p) | PieceCode::kWhiteBit);
}

/// 先後を入れ替えた駒（Noneはそのまま）
constexpr Piece flipSide(Piece p)
{
    return p == Piece::None ? p : static_cast<Piece>(PieceCode::value(p) ^ PieceCode::kWhiteBit);
}

/// 取った駒を持ち駒にしたときの駒（相手の色の生駒）
constexpr Piece capturedToHand(Piece captured) { return flipSide(demote(captured)); }

/// ASCII の SFEN 駒文字（PLNSGBRK / plnsgbrk）を生駒にする。それ以外は None
constexpr Piece asciiToPiece(char ch) noexcept
{
    switch (ch) {
    case 'P': return Piece::BlackPawn;
    case 'L': return Piece::BlackLance;
    case 'N': return Piece::BlackKnight;
    case 'S': return Piece::BlackSilver;
    case 'G': return Piece::BlackGold;
    case 'B': return Piece::BlackBishop;
    case 'R': return Piece::BlackRook;
    case 'K': return Piece::BlackKing;
    case 'p': return Piece::WhitePawn;
    case 'l': return Piece::WhiteLance;
    case 'n': return Piece::WhiteKnight;
    case 's': return Piece::WhiteSilver;
    case 'g': return Piece::WhiteGold;
    case 'b': return Piece::WhiteBishop;
    case 'r': return Piece::WhiteRook;
    case 'k': return Piece::WhiteKing;
    default: return Piece::None;
    }
}

/// 駒の SFEN ASCII 文字（成駒は元の駒の文字。大文字は先手、小文字は後手。None は空白）
constexpr char pieceAsciiLetter(Piece p) noexcept
{
    if (p == Piece::None) return ' ';
    constexpr char kLetters[] = "PLNSGBRK";
    // 成りを戻した駒の種類は 0〜7（歩〜玉）。& 7 で、静的解析にも表の範囲に収まることが分かる
    const char letter = kLetters[static_cast<int>(pieceKind(demote(p))) & 7];
    return isWhitePiece(p) ? static_cast<char>(letter - 'A' + 'a') : letter;
}

/// SFEN の駒の文字（PLNSGBRK。大文字は先手、小文字は後手）を生駒にする。それ以外は None
inline Piece charToPiece(QChar ch)
{
    const char16_t u = ch.unicode();
    return u <= 0x7Fu ? asciiToPiece(static_cast<char>(u)) : Piece::None;
}

/// 駒の SFEN の文字（成駒は元の駒の文字。大文字は先手、小文字は後手。None は空白）
inline QChar pieceLetter(Piece p)
{
    return QLatin1Char(pieceAsciiLetter(p));
}

/// 駒の SFEN の表記（成駒は "+P" の形。None は空）
inline QString pieceSfen(Piece p)
{
    if (p == Piece::None) return {};
    return isPromoted(p) ? QStringLiteral("+") + pieceLetter(p) : QString(pieceLetter(p));
}

/// ログ出力用（SFEN の表記。None は "-"）
inline QDebug operator<<(QDebug debug, Piece p)
{
    QDebugStateSaver saver(debug);
    return debug.noquote().nospace() << (p == Piece::None ? QStringLiteral("-") : pieceSfen(p));
}

#endif // SHOGITYPES_H
