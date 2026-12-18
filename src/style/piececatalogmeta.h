#ifndef PIECECATALOGMETA_H
#define PIECECATALOGMETA_H

/// @file piececatalogmeta.h
/// @brief 15 駒種（公開仕様 v1）の単一メタデータ定義と O(1) 変換ヘルパ

#include "shogitypes.h"

#include <QString>
#include <QStringList>
#include <QStringView>

#include <array>

namespace PieceCatalogMeta {

/// カスタム駒仕様 v1 の 15 駒種数（fu .. ryuu）
inline constexpr int kPieceCount = 15;

struct Entry {
    const char* id;            ///< 公開仕様 v1 識別子 ("fu" .. "ryuu")
    PieceKind kind;            ///< コア駒種（gyoku は PieceKind::King）
    bool required;             ///< 必須駒か（gyoku のみ false）
    bool promoted;             ///< 成駒か（to .. ryuu が true）
    const char* displayName;   ///< QT_TRANSLATE_NOOP("PieceSetRecipe", ...)
    const char* templateKanji; ///< テンプレート書き出し用 1 文字漢字（非翻訳）
};

/// 15 駒種の固定テーブル（0..14 の順は仕様・レシピ・プレビューで共通）
const std::array<Entry, kPieceCount>& entries();

/// 添字 0..14 のエントリ（範囲外は nullptr）
const Entry* entryAt(int index);

/// 添字 0..14 の駒識別子（範囲外は空文字列）
QString pieceId(int index);

/// 駒識別子から添字 0..14（見つからなければ -1）
int indexOfId(QStringView pieceId);

/// コアの Piece から添字 0..14 への O(1) 変換（None / 不正値は -1）
int indexForPiece(Piece piece);

/// コアの Piece から駒識別子 C 文字列への O(1) 変換（None / 不正値は nullptr）
const char* idForPiece(Piece piece);

bool isPromoted(int index);
bool isRequired(int index);

/// UI 表示名（"PieceSetRecipe" コンテキストで翻訳）
QString displayName(int index);

/// 15 種の駒識別子一覧（"fu", "kyou", ..., "ryuu"）
QStringList identifiers();

/// 標準リソースのパス（":/pieces/Sente_<id>45.svg" または ":/pieces/Gote_<id>45.svg"）
QString standardResourcePath(QStringView pieceId, bool gote);

/// ValidationResult::assets キー（"Sente_<id>" または "Gote_<id>"）
QString assetKey(QStringView pieceId, bool gote);

} // namespace PieceCatalogMeta

#endif // PIECECATALOGMETA_H
