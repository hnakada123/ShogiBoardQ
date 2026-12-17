#ifndef PIECESETGENERATOR_H
#define PIECESETGENERATOR_H

/// @file piecesetgenerator.h
/// @brief アプリ内駒制作機能の生成エンジン（フォント検証・ライブプレビュー描画・パス化 SVG パック書き出し）

#include "piecesetrecipe.h"
#include "shogitypes.h"

#include <QCoreApplication>
#include <QIcon>
#include <QList>
#include <QPainterPath>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>

/**
 * @brief PieceSetRecipe からフォント非依存のパス化 SVG 駒セットとライブプレビューを生成する
 */
class PieceSetGenerator
{
    Q_DECLARE_TR_FUNCTIONS(PieceSetGenerator)

public:
    /// 外部フォントファイル（.ttf / .otf / .ttc）の読み込み上限（32 MiB）
    static constexpr qint64 kMaxFontFileBytes = 32LL * 1024 * 1024;
    /// ライブプレビュー用の既定ピクセル解像度（正方形）
    static constexpr int kDefaultPreviewPixelSize = 140;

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

    /// ライブプレビュー用にメモリ内で描画した 15 種 × 先後のアイコン集合
    struct PreviewSet {
        bool valid = false;
        std::array<QIcon, PieceSetRecipe::kPieceCount> sente;
        std::array<QIcon, PieceSetRecipe::kPieceCount> gote;

        QIcon iconFor(Piece piece, bool flipped) const;
    };

    /// レシピで指定された書体の読み込み可否・全 15 駒の未収録グリフ・空文字を検査する
    static FontCheckResult checkFontAndLabels(const PieceSetRecipe& recipe);

    /// ライブプレビュー用に全 30 枚の駒アイコンをメモリ内で高速描画する
    static PreviewSet renderPreviewSet(const PieceSetRecipe& recipe,
                                       int pixelSize = kDefaultPreviewPixelSize);

    /// 画像の駒に小さく重ねる文字の字形（`PieceLettering::unitPaths`。`PieceImageFace::render` に渡す）。
    /// 配置の欄が、描き直すたびに書体を読まないよう先に作る。書体を読めなければ空
    static QList<QPainterPath> labelGlyphs(const PieceSetRecipe& recipe, int pieceIndex);

    /// 指定 1 駒のフォント非依存パス化 SVG バイト列を生成する（gote=true で後手用・光源上→下統一）
    static QByteArray generateSvg(const PieceSetRecipe& recipe, int pieceIndex, bool gote,
                                  QString* errorOut = nullptr);

    /// 全 30 枚の駒画像（文字の駒は SVG、画像の駒は PNG と再編集のための元画像）と manifest.json を
    /// カスタム駒フォルダへ保存・検証し、"custom:<pack_id>" を返す。
    /// overwriteStyleId が非空ならその既存カスタム駒パックを上書き更新する（文字の駒と画像の駒を
    /// 入れ替えた駒の、前の形式のファイルは消す）。
    static QString savePack(const PieceSetRecipe& recipe, const QString& overwriteStyleId = QString(),
                            QString* errorOut = nullptr);

    /// 保存済みカスタム駒パックの manifest.json から再編集用レシピを読み込む。画像の駒は元画像
    /// （`source_<駒ID>.png|jpg`）も読む。元画像の無い画像の駒（書き出したものを取り込んだ駒セット）は、
    /// できあがった駒画像をそのまま持ち、駒の名前を fixedPiecesOut に入れる（位置や文字は変えられない）
    static std::optional<PieceSetRecipe> loadRecipeFromPack(const QString& styleId,
                                                            QString* errorOut = nullptr,
                                                            QStringList* fixedPiecesOut = nullptr);
};

#endif // PIECESETGENERATOR_H
