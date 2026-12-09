/// @file boardimagerenderer.cpp
/// @brief SFEN から盤面画像を描画する実装

#include "boardimagerenderer.h"

#include "boardappearance.h"
#include "boardgeometry.h"
#include "boardrenderer.h"
#include "boardsquaresize.h"
#include "boardstaticlayer.h"
#include "imagefilewriter.h"
#include "sfenutils.h"
#include "sfenvalidator.h"
#include "usimove.h"

#include <QApplication>
#include <QColor>
#include <QGuiApplication>

#include <optional>

QImage BoardImageRenderer::render(const QString& sfen, const Options& options, Failure* failure)
{
    const auto fail = [failure](ErrorKind kind, const QString& message) {
        if (failure) *failure = {kind, message};
        return QImage();
    };
    if (!qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return fail(ErrorKind::InternalError, QStringLiteral("A QApplication (offscreen is fine) is required to render a board"));
    }
    const SfenValidation validation = SfenValidator::validate(sfen);
    if (validation.normalizedSfen.isEmpty()) {
        return fail(ErrorKind::InvalidArgument,
                    QStringLiteral("Invalid SFEN: %1").arg(validation.errors.join(QStringLiteral("; "))));
    }
    // CLI の引数の表（render-board）も同じ範囲を検査する。表を通さずに呼ばれても盤の範囲の外は描かない
    if (options.squareSize < BoardSquareSize::kMin || options.squareSize > BoardSquareSize::kMax) {
        return fail(ErrorKind::InvalidArgument, QStringLiteral("square_size must be between %1 and %2")
                                                    .arg(BoardSquareSize::kMin).arg(BoardSquareSize::kMax));
    }
    std::optional<UsiMove> lastMove;
    if (!options.lastMoveUsi.isEmpty()) {
        lastMove = UsiMove::parse(options.lastMoveUsi);
        if (!lastMove) {
            return fail(ErrorKind::InvalidArgument,
                        QStringLiteral("last_move is not a USI move: %1").arg(options.lastMoveUsi));
        }
    }

    const std::optional<Position> parsed = SfenUtils::positionFromSfenLike(validation.normalizedSfen);
    if (!parsed) {
        return fail(ErrorKind::InvalidArgument, QStringLiteral("Invalid SFEN: %1").arg(sfen));
    }

    BoardGeometry::Params params;
    params.squareSize = options.squareSize;
    params.flipped = options.flip;
    params.font = QGuiApplication::font();

    BoardRenderState state;
    state.position = *parsed;
    state.geometry = BoardGeometry(params);
    state.colors = BoardAppearance::instance().colors();
    state.visuals = BoardAppearance::instance().visuals();
    state.baseFont = params.font;
    state.cards.enabled = true;
    state.cards.showClocks = false;
    state.cards.showTurnBadge = true;
    state.cards.activeSide = parsed->sideToMove();
    state.cards.blackName = options.blackName;
    state.cards.whiteName = options.whiteName;

    if (lastMove) {
        state.highlights.append({BoardHighlightLayer::LastMoveTo, {BoardLocation::board(lastMove->to)}, 1.0});
        // 駒打ちは移動元を強調しない
        if (!lastMove->isDrop()) {
            state.highlights.append({BoardHighlightLayer::LastMoveFrom, {BoardLocation::board(lastMove->from)}, 1.0});
        }
    }

    BoardStaticLayer staticLayer;
    QImage image = BoardRenderer::renderToImage(state, staticLayer);
    if (image.isNull()) return fail(ErrorKind::RenderError, QStringLiteral("Rendering produced an empty image"));
    return image;
}

QStringList BoardImageRenderer::fileSuffixes()
{
    return {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("bmp"),
            QStringLiteral("webp")};
}

bool BoardImageRenderer::renderToFile(const QString& sfen, const QString& outputPath, const Options& options,
                                      Failure* failure, QSize* outSize)
{
    const QImage image = render(sfen, options, failure);
    if (image.isNull()) return false;

    QString writeError;
    if (!ImageFileWriter::write(image, outputPath, {}, &writeError)) {
        if (failure) *failure = {ErrorKind::FileError, QStringLiteral("Failed to write %1: %2").arg(outputPath, writeError)};
        return false;
    }
    if (outSize) *outSize = image.size();
    return true;
}
