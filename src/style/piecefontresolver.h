#ifndef PIECEFONTRESOLVER_H
#define PIECEFONTRESOLVER_H

/// @file piecefontresolver.h
/// @brief アプリ内駒制作機能の書体読み込み・キャッシュ・グリフ検査

#include "piecelettering.h"
#include "piecesetrecipe.h"

#include <QList>
#include <QRawFont>
#include <QString>
#include <QStringList>

#include <optional>

namespace PieceFontResolver {

/// 外部フォントファイル（.ttf / .otf / .ttc）の読み込み上限（32 MiB）
inline constexpr qint64 kMaxFontFileBytes = 32LL * 1024 * 1024;

struct MissingGlyphEntry {
    QString pieceId;
    QString pieceName;
    QString missingChars;
};

struct FontCheckResult {
    bool fontValid = false;
    QString errorMessage;
    QList<MissingGlyphEntry> missingGlyphs;
    QStringList emptyLabelPieces;

    bool canGenerate() const
    {
        return fontValid && missingGlyphs.isEmpty() && emptyLabelPieces.isEmpty();
    }
};

/// レシピで指定された書体（同梱 / 外部ファイル / システム）を QRawFont として読み込む
QRawFont resolveRawFont(const PieceSetRecipe& recipe, QString* errorOut = nullptr);

/// 同一書体に対する QRawFont 読込と PieceLettering（基準 14 字計測）を連続呼び出し間で再利用する
std::optional<PieceLettering> resolveLetteringCached(const PieceSetRecipe& recipe, QString* errorOut = nullptr);

/// レシピで指定された書体の読み込み可否・全 15 駒の未収録グリフ・空文字を検査する
FontCheckResult checkFontAndLabels(const PieceSetRecipe& recipe);

} // namespace PieceFontResolver

#endif // PIECEFONTRESOLVER_H
