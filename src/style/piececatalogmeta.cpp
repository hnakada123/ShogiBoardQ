/// @file piececatalogmeta.cpp
/// @brief 15 駒種（公開仕様 v1）の単一メタデータ定義の実装

#include "piececatalogmeta.h"

#include <QCoreApplication>

namespace PieceCatalogMeta {

namespace {

static_assert(static_cast<int>(PieceKind::Pawn) == 0);
static_assert(static_cast<int>(PieceKind::King) == 7);
static_assert(static_cast<int>(PieceKind::ProPawn) == 8);
static_assert(static_cast<int>(PieceKind::Dragon) == 13);
static_assert(kPieceKindCount == 14);

constexpr std::array<Entry, kPieceCount> kEntries = {{
    {"fu", PieceKind::Pawn, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "歩"), "歩"},
    {"kyou", PieceKind::Lance, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "香"), "香"},
    {"kei", PieceKind::Knight, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "桂"), "桂"},
    {"gin", PieceKind::Silver, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "銀"), "銀"},
    {"kin", PieceKind::Gold, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "金"), "金"},
    {"kaku", PieceKind::Bishop, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "角"), "角"},
    {"hi", PieceKind::Rook, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "飛"), "飛"},
    {"ou", PieceKind::King, true, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "王"), "王"},
    {"gyoku", PieceKind::King, false, false, QT_TRANSLATE_NOOP("PieceSetRecipe", "玉"), "玉"},
    {"to", PieceKind::ProPawn, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "と"), "と"},
    {"narikyou", PieceKind::ProLance, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "成香"), "杏"},
    {"narikei", PieceKind::ProKnight, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "成桂"), "圭"},
    {"narigin", PieceKind::ProSilver, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "成銀"), "全"},
    {"uma", PieceKind::Horse, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "馬"), "馬"},
    {"ryuu", PieceKind::Dragon, true, true, QT_TRANSLATE_NOOP("PieceSetRecipe", "龍"), "龍"},
}};

} // namespace

const std::array<Entry, kPieceCount>& entries()
{
    return kEntries;
}

const Entry* entryAt(int index)
{
    if (index < 0 || index >= kPieceCount) return nullptr;
    return &kEntries[static_cast<std::size_t>(index)];
}

QString pieceId(int index)
{
    const Entry* e = entryAt(index);
    return e ? QString::fromLatin1(e->id) : QString();
}

int indexOfId(QStringView id)
{
    for (int i = 0; i < kPieceCount; ++i) {
        if (id == QLatin1StringView(kEntries[static_cast<std::size_t>(i)].id)) return i;
    }
    return -1;
}

int indexForPiece(Piece piece)
{
    if (piece == Piece::None) return -1;
    const std::uint8_t raw = PieceCode::value(piece);
    const std::uint8_t kindVal = raw & PieceCode::kKindMask;
    if (raw >= 32 || kindVal >= static_cast<std::uint8_t>(kPieceKindCount)) return -1;
    const PieceKind kind = static_cast<PieceKind>(kindVal);
    if (kind == PieceKind::King) return isWhitePiece(piece) ? 8 : 7;
    return kindVal < 7 ? static_cast<int>(kindVal) : static_cast<int>(kindVal) + 1;
}

const char* idForPiece(Piece piece)
{
    const Entry* e = entryAt(indexForPiece(piece));
    return e ? e->id : nullptr;
}

bool isPromoted(int index)
{
    const Entry* e = entryAt(index);
    return e && e->promoted;
}

bool isRequired(int index)
{
    const Entry* e = entryAt(index);
    return e && e->required;
}

QString displayName(int index)
{
    const Entry* e = entryAt(index);
    return e ? QCoreApplication::translate("PieceSetRecipe", e->displayName) : QString();
}

QStringList identifiers()
{
    QStringList list;
    list.reserve(kPieceCount);
    for (const Entry& entry : kEntries) {
        list.append(QString::fromLatin1(entry.id));
    }
    return list;
}

QString standardResourcePath(QStringView id, bool gote)
{
    return QStringLiteral(":/pieces/") + (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
        + id.toString() + QStringLiteral("45.svg");
}

QString assetKey(QStringView id, bool gote)
{
    return (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_")) + id.toString();
}

} // namespace PieceCatalogMeta
